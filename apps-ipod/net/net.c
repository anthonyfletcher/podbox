/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The player's end of the USB network link: the thread that owns lwIP, and
 * the network interface between lwIP and the CDC-NCM driver.
 *
 * The link is point-to-point. The player is 192.168.77.1/24, and its DHCP
 * server gives the computer .2 and no gateway, so the computer sends only
 * this subnet through the link.
 *
 * Parts: the interface, which copies frames between the driver's rings and
 * pbufs; the link coming up (lwIP and its services, DHCP, mDNS and HTTP,
 * the first time, the interface every time) and going down; the thread,
 * which sleeps until the driver reports a frame or a link change, and while
 * the link is up also wakes ten times a second for lwIP's timers and the
 * web server's event streams. Traffic boosts the CPU, which drops back a
 * second after the last frame: at the unboosted clock the stack, the JSON
 * and the covers all run several times slower. On PortalPlayer the USB
 * driver holds the boost for the whole session.
 *
 * lwIP's memory is a fixed array, not a buflib allocation: taking one while
 * music plays would stop and rebuffer it. lwIP starts with the thread, at
 * boot, and stays for the rest of it.
 ****************************************************************************/
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "thread.h"
#include "usb_ncm.h"
#include "usb.h"
#include "settings/settings.h"
#include "lwip/init.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "lwip/timeouts.h"
#include "lwip/etharp.h"
#include "netif/ethernet.h"
#include "net/net.h"
#include "net/dhcp_server.h"
#include "net/mdns.h"
#include "net/http.h"
#include "net/web.h"
#include "net/web_worker.h"
#include "net/web_ui.h"

#define NET_STACK_SIZE          (DEFAULT_STACK_SIZE + 0x1400)
#define Q_NET_WAKE              1
#define TX_FULL_YIELDS          50
#define BOOST_HOLD              HZ

/* lwIP's heap, with room for its two boundary records */
unsigned char net_lwip_heap[MEM_SIZE + 64] __attribute__((aligned(4)));

static long net_stack[NET_STACK_SIZE / sizeof(long)];
static const char net_thread_name[] = "net";
static struct event_queue net_queue;
static volatile bool wake_posted;

static struct netif ncm_netif;
static bool link_live;
#ifdef HAVE_ADJUSTABLE_CPU_FREQ
static bool boosted;
static long last_frame;
#endif

u32_t sys_now(void)
{
    return current_tick * (1000 / HZ);
}

/* The interface */

/* The driver holds fewer frames than TCP sends at once: a full ring is
 * waited out, as the USB thread empties it in moments, since a dropped
 * segment costs a retransmission timeout */
static err_t ncm_linkoutput(struct netif *netif, struct pbuf *p)
{
    static uint8_t frame[USB_NCM_FRAME_MAX];
    const void *data = p->payload;

    (void)netif;
    if(p->tot_len > USB_NCM_FRAME_MAX)
        return ERR_IF;
    if(p->next) {
        pbuf_copy_partial(p, frame, p->tot_len, 0);
        data = frame;
    }
    for(int i = 0; i < TX_FULL_YIELDS; i++) {
        if(usb_ncm_tx(data, p->tot_len))
            return ERR_OK;
        if(!usb_ncm_link_up())
            break;
        yield();
    }
    return ERR_MEM;
}

static err_t ncm_netif_init(struct netif *netif)
{
    netif->name[0] = 'u';
    netif->name[1] = 'n';
    netif->output = etharp_output;
    netif->linkoutput = ncm_linkoutput;
    netif->mtu = 1500;
    netif->hwaddr_len = ETH_HWADDR_LEN;
    netif->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP
                   | NETIF_FLAG_ETHERNET;
    return ERR_OK;
}

/* The CPU boosted while frames come, and let go a while after the last;
 * `traffic` false only asks whether that while is over */
static void boost(bool traffic)
{
#ifdef HAVE_ADJUSTABLE_CPU_FREQ
    if(traffic) {
        last_frame = current_tick;
        if(!boosted) {
            cpu_boost(true);
            boosted = true;
        }
    } else if(boosted && (!link_live
                          || TIME_AFTER(current_tick,
                                        last_frame + BOOST_HOLD))) {
        cpu_boost(false);
        boosted = false;
    }
#else
    (void)traffic;
#endif
}

static void frames_in(void)
{
    const uint8_t *frame;
    int len;

    while((len = usb_ncm_rx_get(&frame)) > 0) {
        boost(true);
        if(link_live) {
            struct pbuf *p = pbuf_alloc(PBUF_RAW, len, PBUF_POOL);

            if(p) {
                pbuf_take(p, frame, len);
                if(ncm_netif.input(p, &ncm_netif) != ERR_OK)
                    pbuf_free(p);
            }
        }
        usb_ncm_rx_done();
    }
}

/* The link */

/* The stack, once, as the thread starts: a link that opens then has only
 * the interface to bring up, the first after a start as every other */
static void stack_start(void)
{
    ip4_addr_t ip, mask, client;

    IP4_ADDR(&ip, 192, 168, 77, 1);
    IP4_ADDR(&mask, 255, 255, 255, 0);
    IP4_ADDR(&client, 192, 168, 77, 2);
    lwip_init();
    netif_add(&ncm_netif, &ip, &mask, IP4_ADDR_ANY4, NULL,
              ncm_netif_init, ethernet_input);
    netif_set_default(&ncm_netif);
    dhcp_server_start(&ip, &client, &mask);
    mdns_start(&ip);
    http_start();
}

static void link_up(void)
{
    /* The address follows the serial number, set at enumeration */
    usb_ncm_device_mac(ncm_netif.hwaddr);
    netif_set_up(&ncm_netif);
    netif_set_link_up(&ncm_netif);
    /* On Ask the question comes first, and this after it if the network
     * stays; screens/system/usb_choice.c */
    if(global_settings.usb_mode != USB_MODE_ASK)
        web_ui_post(WEB_UI_SPLASH, NULL, NULL);
}

static void link_down(void)
{
    http_abort_all();
    netif_set_link_down(&ncm_netif);
    netif_set_down(&ncm_netif);
}

/* The thread */

/* On the USB thread, for every frame: one wake is enough until the thread
 * has looked */
static void net_notify(void)
{
    if(!wake_posted) {
        wake_posted = true;
        queue_post(&net_queue, Q_NET_WAKE, 0);
    }
}

static void NORETURN_ATTR net_thread(void)
{
    struct queue_event ev;

    stack_start();
    while(1) {
        queue_wait_w_tmo(&net_queue, &ev, link_live ? HZ/10 : TIMEOUT_BLOCK);
        wake_posted = false;

        if(usb_ncm_link_up() != link_live) {
            link_live = !link_live;
            if(link_live)
                link_up();
            else
                link_down();
        }
        frames_in();
        if(link_live) {
            sys_check_timeouts();
            web_tick();
        }
        boost(false);
    }
}

void net_init(void)
{
    web_worker_init();
    queue_init(&net_queue, false);
    if(create_thread(net_thread, net_stack, sizeof(net_stack), 0,
                     net_thread_name IF_PRIO(, PRIORITY_SYSTEM)
                     IF_COP(, CPU)))
        usb_ncm_set_notify(net_notify);
}

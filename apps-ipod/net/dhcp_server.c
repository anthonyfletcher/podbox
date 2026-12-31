/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * A DHCP server (RFC 2131) for the one computer at the other end of the USB
 * network link. It hands out a single address, always the same one.
 *
 * Its replies carry the message type, the server's address, the lease and
 * the subnet mask, and never a router (option 3), a DNS server (option 6)
 * or routes (option 121): without them the computer has no default route
 * through the link, so its internet traffic never comes this way.
 *
 * Parts: the request, read into a buffer and its options looked up; the
 * reply, built in a buffer and broadcast, since the computer has no
 * address to send to yet.
 ****************************************************************************/
#include <stdbool.h>
#include <string.h>
#include "config.h"
#include "system.h"
#include "usb.h"
#include "system/debug_log.h"
#include "lwip/udp.h"
#include "lwip/pbuf.h"
#include "lwip/ip_addr.h"
#include "net/dhcp_server.h"

#define PORT_SERVER             67
#define PORT_CLIENT             68

#define BOOTREQUEST             1
#define BOOTREPLY               2

#define DHCPDISCOVER            1
#define DHCPOFFER               2
#define DHCPREQUEST             3
#define DHCPACK                 5
#define DHCPNAK                 6
#define DHCPINFORM              8

#define OPT_PAD                 0
#define OPT_SUBNET_MASK         1
#define OPT_REQUESTED_IP        50
#define OPT_LEASE_TIME          51
#define OPT_MESSAGE_TYPE        53
#define OPT_SERVER_ID           54
#define OPT_END                 255

/* The fixed BOOTP part, then the magic cookie, then the options */
#define AT_OP                   0
#define AT_HTYPE                1
#define AT_HLEN                 2
#define AT_XID                  4
#define AT_FLAGS                10
#define AT_CIADDR               12
#define AT_YIADDR               16
#define AT_SIADDR               20
#define AT_CHADDR               28
#define AT_COOKIE               236
#define AT_OPTIONS              240
#define BOOTP_MIN               300     /* shorter replies some clients drop */
#define MSG_MAX                 576

#define LEASE_SECONDS           86400

static const uint8_t cookie[4] = { 99, 130, 83, 99 };

static struct udp_pcb *pcb;
static ip4_addr_t server_ip, client_ip, subnet_mask;
static uint8_t msg[MSG_MAX];

/* The request */

/* A message and its answer in the Network Log, with the client's MAC */
static void log_message(const char *message, const char *answer)
{
    const uint8_t *m = &msg[AT_CHADDR];

    debug_log(DEBUG_LOG_NETWORK, "dhcp %s from %02x:%02x:%02x:%02x:%02x:%02x"
              ": %s", message, m[0], m[1], m[2], m[3], m[4], m[5], answer);
}

/* The option's value and its length, or NULL when it is absent */
static const uint8_t *option(int len, int code, int *optlen)
{
    int at = AT_OPTIONS;

    while(at < len) {
        int c = msg[at];

        if(c == OPT_END)
            break;
        if(c == OPT_PAD) {
            at++;
            continue;
        }
        if(at + 2 > len || at + 2 + msg[at + 1] > len)
            break;
        if(c == code) {
            *optlen = msg[at + 1];
            return &msg[at + 2];
        }
        at += 2 + msg[at + 1];
    }
    return NULL;
}

static bool option_is_ip(int len, int code, const ip4_addr_t *ip)
{
    int optlen;
    const uint8_t *v = option(len, code, &optlen);

    return v && optlen == 4 && memcmp(v, &ip->addr, 4) == 0;
}

/* The reply */

static uint8_t *put_option(uint8_t *p, int code, const void *value, int len)
{
    *p++ = code;
    *p++ = len;
    memcpy(p, value, len);
    return p + len;
}

/* Built over the request in msg, keeping its xid, flags and chaddr */
static void reply(struct netif *netif, int type, bool give_address)
{
    struct pbuf *p;
    uint8_t *o;
    uint8_t mtype = type;
    uint32_t lease = lwip_htonl(LEASE_SECONDS);
    int len;

    msg[AT_OP] = BOOTREPLY;
    memset(&msg[AT_CIADDR], 0, AT_CHADDR - AT_CIADDR);
    if(give_address)
        memcpy(&msg[AT_YIADDR], &client_ip.addr, 4);
    memcpy(&msg[AT_SIADDR], &server_ip.addr, 4);
    memset(&msg[AT_CHADDR + 16], 0, AT_COOKIE - (AT_CHADDR + 16));
    memcpy(&msg[AT_COOKIE], cookie, 4);

    o = &msg[AT_OPTIONS];
    o = put_option(o, OPT_MESSAGE_TYPE, &mtype, 1);
    o = put_option(o, OPT_SERVER_ID, &server_ip.addr, 4);
    if(type != DHCPNAK) {
        if(give_address)
            o = put_option(o, OPT_LEASE_TIME, &lease, 4);
        o = put_option(o, OPT_SUBNET_MASK, &subnet_mask.addr, 4);
    }
    *o++ = OPT_END;
    len = o - msg;
    if(len < BOOTP_MIN) {
        memset(o, OPT_PAD, BOOTP_MIN - len);
        len = BOOTP_MIN;
    }

    p = pbuf_alloc(PBUF_TRANSPORT, len, PBUF_RAM);
    if(!p)
        return;
    pbuf_take(p, msg, len);
    udp_sendto_if(pcb, p, IP4_ADDR_BROADCAST, PORT_CLIENT, netif);
    pbuf_free(p);
}

static void dhcp_recv(void *arg, struct udp_pcb *upcb, struct pbuf *p,
                      const ip_addr_t *addr, u16_t port)
{
    struct netif *netif = ip_current_input_netif();
    int len = pbuf_copy_partial(p, msg, sizeof(msg), 0);
    int optlen;
    const uint8_t *type;

    (void)arg;
    (void)upcb;
    (void)addr;
    (void)port;
    pbuf_free(p);

    if(len < AT_OPTIONS || msg[AT_OP] != BOOTREQUEST || msg[AT_HTYPE] != 1
       || msg[AT_HLEN] != 6 || memcmp(&msg[AT_COOKIE], cookie, 4) != 0)
        return;
    type = option(len, OPT_MESSAGE_TYPE, &optlen);
    if(!type || optlen != 1)
        return;
    usb_network_answered();

    switch(*type) {
    case DHCPDISCOVER:
        log_message("DISCOVER", "OFFER");
        reply(netif, DHCPOFFER, true);
        break;
    case DHCPREQUEST: {
        int idlen;
        ip4_addr_t asked;

        /* Answering another server's offer is not ours to refuse */
        if(option(len, OPT_SERVER_ID, &idlen)
           && !option_is_ip(len, OPT_SERVER_ID, &server_ip)) {
            log_message("REQUEST", "another server's offer, left");
            break;
        }
        /* Selecting or renewing: the address is in option 50 or ciaddr */
        memcpy(&asked.addr, &msg[AT_CIADDR], 4);
        if(option_is_ip(len, OPT_REQUESTED_IP, &client_ip)
           || ip4_addr_eq(&asked, &client_ip)) {
            log_message("REQUEST", "ACK");
            reply(netif, DHCPACK, true);
        } else {
            log_message("REQUEST", "NAK, not the address it is given");
            reply(netif, DHCPNAK, false);
        }
        break;
    }
    case DHCPINFORM:
        log_message("INFORM", "ACK");
        reply(netif, DHCPACK, false);
        break;
    default:
        break;
    }
}

void dhcp_server_start(const ip4_addr_t *server, const ip4_addr_t *client,
                       const ip4_addr_t *mask)
{
    server_ip = *server;
    client_ip = *client;
    subnet_mask = *mask;
    if(pcb)
        return;
    pcb = udp_new();
    if(!pcb)
        return;
    udp_bind(pcb, IP4_ADDR_ANY, PORT_SERVER);
    udp_recv(pcb, dhcp_recv, NULL);
}

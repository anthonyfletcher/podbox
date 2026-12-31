/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * An mDNS responder (RFC 6762) for one name, podbox.local, so the computer
 * at the other end of the USB network link can reach the player by name.
 *
 * It answers A and ANY questions for the name with its address, and AAAA
 * questions with an NSEC record saying the name has an A record and
 * nothing else (RFC 6762 6.1): a computer asks for both, and one left
 * unanswered holds the lookup up for its timeout, five seconds on a Mac.
 * There is no probing, since the link has one other host. An answer goes
 * to the multicast group, or straight back to a one-shot querier (one not
 * sending from port 5353), which also needs its question and id echoed.
 *
 * Parts: the query, its names read with compression; the answer, built in
 * a buffer and sent.
 ****************************************************************************/
#include <stdbool.h>
#include <string.h>
#include "config.h"
#include "system.h"
#include "system/debug_log.h"
#include "lwip/udp.h"
#include "lwip/pbuf.h"
#include "lwip/ip_addr.h"
#include "net/mdns.h"

#define MDNS_PORT               5353
#define MDNS_TTL                120
#define LEGACY_TTL              10

#define TYPE_A                  1
#define TYPE_AAAA               28
#define TYPE_NSEC               47
#define TYPE_ANY                255
#define CLASS_IN                1
#define CLASS_FLUSH             0x8000
#define FLAG_RESPONSE           0x8000
#define FLAG_AUTHORITATIVE      0x0400

#define HEADER_LEN              12
#define MSG_MAX                 512
#define NAME_MAX                64
#define POINTER_HOPS            8

static const char host_name[] = "podbox.local";

static struct udp_pcb *pcb;
static ip4_addr_t self_ip;
static uint8_t msg[MSG_MAX];
static uint8_t answer[MSG_MAX];

static int get16(const uint8_t *p)
{
    return (p[0] << 8) | p[1];
}

static uint8_t *put16(uint8_t *p, int v)
{
    p[0] = v >> 8;
    p[1] = v;
    return p + 2;
}

/* The query */

/* The name at `at`, dotted and lower case, into `out`; the offset just past
 * it where it starts, or -1 when it is malformed */
static int read_name(int len, int at, char *out)
{
    int end = -1, hops = 0, n = 0;

    while(at < len) {
        int c = msg[at];

        if(c == 0) {
            out[n] = '\0';
            return end >= 0 ? end : at + 1;
        }
        if((c & 0xc0) == 0xc0) {
            if(at + 1 >= len || ++hops > POINTER_HOPS)
                return -1;
            if(end < 0)
                end = at + 2;
            at = ((c & 0x3f) << 8) | msg[at + 1];
            continue;
        }
        if(c > 63 || at + 1 + c > len || n + c + 1 >= NAME_MAX)
            return -1;
        if(n)
            out[n++] = '.';
        for(int i = 1; i <= c; i++) {
            int ch = msg[at + i];
            out[n++] = (ch >= 'A' && ch <= 'Z') ? ch + 'a' - 'A' : ch;
        }
        at += 1 + c;
    }
    return -1;
}

/* The answer */

static uint8_t *put_name(uint8_t *p)
{
    const char *label = host_name;

    while(*label) {
        const char *dot = strchr(label, '.');
        int n = dot ? dot - label : (int)strlen(label);

        *p++ = n;
        memcpy(p, label, n);
        p += n;
        label += n + (dot ? 1 : 0);
    }
    *p++ = 0;
    return p;
}

/* A record's name, type, class and TTL */
static uint8_t *put_record(uint8_t *p, int type, bool legacy)
{
    p = put_name(p);
    p = put16(p, type);
    p = put16(p, legacy ? CLASS_IN : CLASS_IN | CLASS_FLUSH);
    p = put16(p, 0);
    return put16(p, legacy ? LEGACY_TTL : MDNS_TTL);
}

static uint8_t *put_a(uint8_t *p, bool legacy)
{
    p = put_record(p, TYPE_A, legacy);
    p = put16(p, 4);
    memcpy(p, &self_ip.addr, 4);
    return p + 4;
}

/* NSEC naming the name itself, its bitmap holding type A alone */
static uint8_t *put_nsec(uint8_t *p, bool legacy)
{
    uint8_t *rdlength;

    p = put_record(p, TYPE_NSEC, legacy);
    rdlength = p;
    p = put_name(p + 2);
    *p++ = 0;                           /* window 0 */
    *p++ = 1;                           /* one byte of bitmap */
    *p++ = 0x80 >> TYPE_A;
    put16(rdlength, p - rdlength - 2);
    return p;
}

/* The address for an A or ANY question, with the NSEC beside it; the NSEC
 * alone for AAAA */
static void send_answer(struct netif *netif, const ip_addr_t *addr,
                        u16_t port, int id, bool legacy, int qtype)
{
    struct pbuf *b;
    uint8_t *p = answer;
    bool address = qtype != TYPE_AAAA;

    p = put16(p, legacy ? id : 0);
    p = put16(p, FLAG_RESPONSE | FLAG_AUTHORITATIVE);
    p = put16(p, legacy ? 1 : 0);
    p = put16(p, 1);
    p = put16(p, 0);
    p = put16(p, address ? 1 : 0);
    if(legacy) {
        p = put_name(p);
        p = put16(p, qtype);
        p = put16(p, CLASS_IN);
    }
    if(address) {
        p = put_a(p, legacy);
        p = put_nsec(p, legacy);
    } else {
        p = put_nsec(p, legacy);
    }

    b = pbuf_alloc(PBUF_TRANSPORT, p - answer, PBUF_RAM);
    if(!b)
        return;
    pbuf_take(b, answer, p - answer);
    if(legacy) {
        udp_sendto_if(pcb, b, addr, port, netif);
    } else {
        ip_addr_t group;

        IP_ADDR4(&group, 224, 0, 0, 251);
        udp_sendto_if(pcb, b, &group, MDNS_PORT, netif);
    }
    pbuf_free(b);
}

static void mdns_recv(void *arg, struct udp_pcb *upcb, struct pbuf *p,
                      const ip_addr_t *addr, u16_t port)
{
    struct netif *netif = ip_current_input_netif();
    int len = pbuf_copy_partial(p, msg, sizeof(msg), 0);
    int questions, at = HEADER_LEN;
    char name[NAME_MAX];

    (void)arg;
    (void)upcb;
    pbuf_free(p);

    if(len < HEADER_LEN || (get16(&msg[2]) & FLAG_RESPONSE))
        return;
    questions = get16(&msg[4]);
    while(questions-- > 0) {
        int type;

        at = read_name(len, at, name);
        if(at < 0 || at + 4 > len)
            return;
        type = get16(&msg[at]);
        if((get16(&msg[at + 2]) & ~CLASS_FLUSH) == CLASS_IN
           && (type == TYPE_A || type == TYPE_ANY || type == TYPE_AAAA)
           && strcmp(name, host_name) == 0) {
            debug_log(DEBUG_LOG_NETWORK, "mdns %s asked by %s, answered%s",
                      type == TYPE_A ? "A" : type == TYPE_AAAA ? "AAAA"
                                                              : "ANY",
                      ipaddr_ntoa(addr),
                      port != MDNS_PORT ? " to its own port" : "");
            send_answer(netif, addr, port, get16(&msg[0]),
                        port != MDNS_PORT, type);
            return;
        }
        at += 4;
    }
}

void mdns_start(const ip4_addr_t *self)
{
    self_ip = *self;
    if(pcb)
        return;
    pcb = udp_new();
    if(!pcb)
        return;
    pcb->ttl = 255;
    udp_bind(pcb, IP4_ADDR_ANY, MDNS_PORT);
    udp_recv(pcb, mdns_recv, NULL);
}

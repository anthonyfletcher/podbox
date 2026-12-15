/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Starting the CSR8811 radio of the HiFi Walker H2's hardware revisions 1 to
 * 3, as the stock firmware's `bccmd -t bcsp psload -r csr8811.psr` does: a
 * BCSP link at 115200 with even parity (ubcsp.c, CSR's MicroBCSP), every
 * `&key = words` line of the .psr file written to the chip's RAM store as a
 * BCCMD PS write, then a warm reset. The file sets the host interface to H4
 * at 3 Mbaud, which is how the chip comes back.
 *
 * Packet layouts are BlueZ's (tools/csr_bcsp.c, tools/bccmd.c, 5.50): a
 * BCCMD rides in HCI vendor command 0xFC00 behind payload descriptor 0xC2,
 * on BCSP channel 5, reliable; the reply is vendor event 0xFF.
 *
 * Parts, in order:
 *   - ubcsp's UART
 *   - BCCMD
 *   - the .psr file
 ****************************************************************************/

#include <stdio.h>
#include <string.h>
#include "config.h"
#include "kernel.h"
#include "file.h"
#include "uart-x1000.h"
#include "ubcsp.h"
#include "csr-bcsp.h"

#define PORT PORT_UART0

/** ubcsp's UART **/

/* ubcsp hands over one byte at a time; they go out together after each
 * poll */
static uint8_t tx_buf[64];
static size_t tx_len;
/* A send that did not finish: the chip never took the bytes */
static bool tx_stalled;

/* Neither direction waits without a limit: a radio that does not answer
 * must fail the start, not hang the caller, which can be the UI thread */
static void tx_flush(void)
{
    if (tx_len && !uart_tx_timeout(PORT, tx_buf, tx_len, HZ / 2))
        tx_stalled = true;
    tx_len = 0;
}

void put_uart(uint8 c)
{
    if (tx_len == sizeof tx_buf)
        tx_flush();
    tx_buf[tx_len++] = c;
}

uint8 get_uart(uint8 *c)
{
    return uart_pending_rx(PORT) && uart_rx_timeout(PORT, c, 1, 1) == 1;
}

static struct ubcsp_packet tx_packet, rx_packet;
static uint8 tx_payload[256], rx_payload[256];

static void rx_arm(void)
{
    rx_packet.length = sizeof rx_payload;
    ubcsp_receive_packet(&rx_packet);
}

/* Poll until one of `want` happens or `tmo` ticks pass; the activity seen */
static uint8 bcsp_wait(uint8 want, int tmo)
{
    long end = current_tick + tmo;

    while (TIME_BEFORE(current_tick, end))
    {
        uint8 activity = 0;
        uint8 delay = ubcsp_poll(&activity);

        tx_flush();
        if (activity & want)
            return activity;
        if (activity & UBCSP_PACKET_RECEIVED)
            rx_arm();       /* not the reply: listen again */
        if (delay)
            yield();
    }
    return 0;
}

/** BCCMD **/

#define BCCMD_SETREQ        0x0002
#define VARID_WARM_RESET    0x4002
#define VARID_PS            0x7003
#define STORES_PSRAM        0x0008

static uint16_t seqnum;

/* As csr_bcsp.c's do_command(): a set request, its reply's status checked.
 * A reset has no reply. */
static bool bccmd_set(uint16_t varid, const uint8_t *value, uint16_t length)
{
    uint16_t size = length < 8 ? 9 : (length + 1) / 2 + 5;   /* words */
    uint8 *cp = tx_payload;

    if ((size_t)size * 2 + 4 > sizeof tx_payload)
        return false;
    memset(cp, 0, size * 2 + 4);
    cp[0] = 0x00;           /* HCI vendor command 0xFC00 */
    cp[1] = 0xfc;
    cp[2] = size * 2 + 1;
    cp[3] = 0xc2;           /* BCCMD, one whole fragment */
    cp[4] = BCCMD_SETREQ & 0xff;
    cp[5] = BCCMD_SETREQ >> 8;
    cp[6] = size & 0xff;
    cp[7] = size >> 8;
    cp[8] = seqnum & 0xff;
    cp[9] = seqnum >> 8;
    cp[10] = varid & 0xff;
    cp[11] = varid >> 8;
    if (length)
        memcpy(cp + 14, value, length);
    seqnum++;

    rx_arm();
    tx_packet.channel = 5;
    tx_packet.reliable = 1;
    tx_packet.use_crc = 0;
    tx_packet.length = size * 2 + 4;
    tx_packet.payload = cp;
    ubcsp_send_packet(&tx_packet);

    /* One loop for both, as the reply can come in the poll that sees the
     * command acknowledged */
    bool sent = false;
    long end = current_tick + HZ * 2;

    while (TIME_BEFORE(current_tick, end))
    {
        uint8 activity = 0;
        uint8 delay = ubcsp_poll(&activity);

        tx_flush();
        if (activity & UBCSP_PACKET_SENT)
        {
            if (varid == VARID_WARM_RESET)
                return true;
            sent = true;
            end = current_tick + HZ * 2;
        }
        if (activity & UBCSP_PACKET_RECEIVED)
        {
            if (sent && rx_packet.channel == 5 && rx_payload[0] == 0xff)
                return rx_payload[2] == 0xc2
                    && (rx_payload[11] | rx_payload[12] << 8) == 0;
            rx_arm();
            end = current_tick + HZ * 2;
        }
        if (delay)
            yield();
    }
    return false;
}

/** the .psr file **/

/* Room for the stock csr8811.psr, about 4 KB, twice over */
static char psr[8192];
static uint16_t last_key;
static char step[40];

static int hexval(char c)
{
    return c >= '0' && c <= '9' ? c - '0'
         : c >= 'a' && c <= 'f' ? c - 'a' + 10
         : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/* A hex number at *p, as strtol(p, &end, 16) reads one; false if none */
static bool hex_word(const char **p, uint16_t *out)
{
    const char *s = *p;
    unsigned long v = 0;
    int d, n = 0;

    while (*s == ' ' || *s == '\t')
        s++;
    while ((d = hexval(*s)) >= 0)
    {
        v = v << 4 | d;
        s++;
        n++;
    }
    if (!n)
        return false;
    *out = v;
    *p = s;
    return true;
}

/* One `&key = word word ...` line, as bccmd's parse_line() reads it; any
 * other line is a comment */
static bool load_line(const char *line)
{
    uint8_t array[256];
    uint16_t key, word, n = 0;
    const char *p = line + 1;

    if (line[0] != '&' || !hex_word(&p, &key))
        return true;
    p = strchr(p, '=');
    if (!p)
        return true;
    p++;
    while ((size_t)(6 + 2 * n + 2) <= sizeof array && hex_word(&p, &word))
    {
        array[6 + 2 * n] = word & 0xff;
        array[7 + 2 * n] = word >> 8;
        n++;
    }
    last_key = key;
    array[0] = key & 0xff;
    array[1] = key >> 8;
    array[2] = n & 0xff;
    array[3] = n >> 8;
    array[4] = STORES_PSRAM & 0xff;
    array[5] = STORES_PSRAM >> 8;
    return bccmd_set(VARID_PS, array, 6 + 2 * n);
}

static const char *failed(const char *what)
{
    snprintf(step, sizeof step, "csr: %s%s", what,
             tx_stalled ? ", send stalled" : "");
    return step;
}

const char *csr_bcsp_psload(int fd)
{
    ssize_t len = read(fd, psr, sizeof psr - 1);

    if (len <= 0)
        return "csr: .psr unreadable";
    psr[len] = '\0';

    /* The link first, as csr_open_bcsp() waits for it */
    tx_len = 0;
    tx_stalled = false;
    seqnum = 0;
    memset(&tx_packet, 0, sizeof tx_packet);
    memset(&rx_packet, 0, sizeof rx_packet);
    rx_packet.payload = rx_payload;
    ubcsp_initialize();
    rx_arm();
    if (!(bcsp_wait(UBCSP_PACKET_SENT, HZ * 3) & UBCSP_PACKET_SENT))
        return failed("no link");

    for (char *line = psr; *line; )
    {
        char *end = line;
        while (*end && *end != '\r' && *end != '\n')
            end++;
        bool last = *end == '\0';
        *end = '\0';
        if (!load_line(line))
        {
            char what[24];
            snprintf(what, sizeof what, "key %04x refused", last_key);
            return failed(what);
        }
        if (last)
            break;
        line = end + 1;
    }
    /* The stock file lets the chip deep sleep and signal the host on its
     * PIO3 before it sends; nothing here answers that signal, so keep it
     * awake and drop the signal */
    if (!load_line("&0229 = 0000")
        || !load_line("&01c7 = 0000 03e8 0005 0020"))
        return failed("sleep keys refused");
    return bccmd_set(VARID_WARM_RESET, NULL, 0) ? NULL : failed("reset");
}

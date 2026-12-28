/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Debug > USB HID probe: the HID side of the device on the host port, such
 * as the buttons of a Bluetooth dongle or a DAC.
 *
 * Opening it writes the device, its whole configuration and each HID
 * interface's report descriptor to usb.log. While it is open, each report
 * the descriptors declare as input is read with GET_REPORT, and every change
 * is shown and logged with its tick. GET_REPORT returns the state at the
 * moment it is asked, so a press shorter than one round of reads can be
 * missed; the report descriptor is what says which buttons a device has.
 *
 * The port must already be a host with the device enumerated: USB DAC
 * Output's Turn On, or Debug > USB host probe.
 ****************************************************************************/

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "config.h"
#include "kernel.h"
#include "file.h"
#include "usb.h"
#include "usb_ch9.h"
#include "usb_drv.h"
#include "input/action.h"
#include "widgets/list.h"
#include "widgets/splash.h"
#include "system/debug_log.h"
#include "screens/system/hid_probe.h"

#define USB_DT_HID          0x21
#define USB_DT_REPORT       0x22
#define HID_REQ_GET_REPORT  0x01
#define HID_REPORT_INPUT    1

#define MAX_IFACES  4
#define MAX_REPORTS 8       /* per interface */
#define REPORT_MAX  64
#define HISTORY     8
#define FAIL_LIMIT  3       /* failures in a row before a report is dropped */

/* Usage pages an input report was declared under */
#define PAGE_DESKTOP    0x01
#define PAGE_TELEPHONY  0x02
#define PAGE_CONSUMER   0x04
#define PAGE_VENDOR     0x08
#define PAGE_OTHER      0x10

struct hid_report {
    int id;                 /* 0: the interface numbers no reports */
    int len;                /* last read, -1 before the first */
    int fails;
    uint8_t data[REPORT_MAX];
};

struct hid_iface {
    int num;
    int rdesc_len;          /* from the HID descriptor */
    int rdesc_read;         /* what GET_DESCRIPTOR returned, -1 failed */
    int ep, mps, interval;  /* its interrupt IN endpoint, 0 if none */
    unsigned pages;
    int nreports;
    struct hid_report reports[MAX_REPORTS];
};

static struct hid_iface ifaces[MAX_IFACES];
static int nifaces;
static int dev_addr;
static unsigned reads, changes, failures;
static char history[HISTORY][80];
static int history_next;
static uint8_t rdesc[1024];
static char line[200];

/* Appends one line to usb.log; open, write and close, since lines come at
 * the rate buttons are pressed */
static void log_line(const char *text)
{
    int fd = debug_log_open(DEBUG_LOG_USB);

    if (fd < 0)
        return;
    fdprintf(fd, "%ld HID %s\n", current_tick, text);
    debug_log_close(DEBUG_LOG_USB, fd);
}

/* Bytes as hex, 32 to a log line, each line headed by its offset */
static void log_hex(const char *what, const uint8_t *p, int n)
{
    int fd = debug_log_open(DEBUG_LOG_USB);

    if (fd < 0)
        return;
    fdprintf(fd, "%ld HID %s, %d bytes:\n", current_tick, what, n);
    for (int i = 0; i < n; i += 32)
    {
        int len = snprintf(line, sizeof line, "  %04x:", i);

        for (int j = i; j < n && j < i + 32; j++)
            len += snprintf(line + len, sizeof line - len, " %02x", p[j]);
        fdprintf(fd, "%s\n", line);
    }
    debug_log_close(DEBUG_LOG_USB, fd);
}

static int hex(char *out, size_t size, const uint8_t *p, int n)
{
    int len = 0;

    out[0] = '\0';
    for (int i = 0; i < n && len + 3 < (int)size; i++)
        len += snprintf(out + len, size - len, "%02x", p[i]);
    return len;
}

/* The input reports a report descriptor declares, and the usage pages they
 * sit under. Short items only; a long item is skipped. */
static void parse_rdesc(struct hid_iface *h, const uint8_t *p, int n)
{
    int id = 0;
    unsigned page = 0;

    for (int i = 0; i < n; )
    {
        int b = p[i], size, tag;
        uint32_t v = 0;

        if (b == 0xfe)
        {
            if (i + 1 >= n)
                break;
            i += 3 + p[i + 1];
            continue;
        }
        size = (b & 3) == 3 ? 4 : b & 3;
        tag = b & 0xfc;
        if (i + 1 + size > n)
            break;
        for (int k = 0; k < size; k++)
            v |= (uint32_t)p[i + 1 + k] << (8 * k);
        i += 1 + size;

        if (tag == 0x04)                    /* Usage Page */
            page = v;
        else if (tag == 0x84)               /* Report ID */
            id = v;
        else if (tag == 0x80)               /* Input */
        {
            bool known = false;

            h->pages |= page == 0x01 ? PAGE_DESKTOP
                      : page == 0x0b ? PAGE_TELEPHONY
                      : page == 0x0c ? PAGE_CONSUMER
                      : page >= 0xff00 ? PAGE_VENDOR : PAGE_OTHER;
            for (int r = 0; r < h->nreports; r++)
                known |= h->reports[r].id == id;
            if (!known && h->nreports < MAX_REPORTS)
            {
                h->reports[h->nreports].id = id;
                h->reports[h->nreports].len = -1;
                h->nreports++;
            }
        }
    }
}

/* Each alternate-0 HID interface in the configuration, with its report
 * descriptor's length and its interrupt IN endpoint */
static void find_ifaces(const struct usb_drv_host_enum *e)
{
    struct hid_iface *h = NULL;

    nifaces = 0;
    for (int i = 0; i + 2 <= e->cfg_len && e->cfg[i] >= 2; i += e->cfg[i])
    {
        const uint8_t *c = &e->cfg[i];

        if (i + c[0] > e->cfg_len)
            break;
        if (c[1] == USB_DT_INTERFACE && c[0] >= 9)
        {
            h = NULL;
            if (c[5] == USB_CLASS_HID && c[3] == 0 && nifaces < MAX_IFACES)
            {
                h = &ifaces[nifaces++];
                memset(h, 0, sizeof *h);
                h->num = c[2];
            }
        }
        else if (h && c[1] == USB_DT_HID && c[0] >= 9)
        {
            for (int k = 0; k < c[5] && 6 + 3 * k + 2 < c[0]; k++)
                if (c[6 + 3 * k] == USB_DT_REPORT)
                    h->rdesc_len = c[7 + 3 * k] | c[8 + 3 * k] << 8;
        }
        else if (h && c[1] == USB_DT_ENDPOINT && c[0] >= 7 &&
                 (c[3] & 3) == USB_ENDPOINT_XFER_INT && (c[2] & USB_DIR_IN)
                 && !h->ep)
        {
            h->ep = c[2];
            h->mps = (c[4] | c[5] << 8) & 0x7ff;
            h->interval = c[6];
        }
    }
}

/* Everything the screen knows at entry, into usb.log */
static void log_device(const struct usb_drv_host_enum *e)
{
    const uint8_t *d = e->dev;
#ifdef HAVE_USB_HOST_AUDIO
    const struct usb_dac_auto_record *a = usb_get_dac_auto_record();
#endif

    debug_log_header(DEBUG_LOG_USB, "HID probe opened");
    snprintf(line, sizeof line, "device %02x%02x:%02x%02x \"%s\" \"%s\" "
             "%s speed, hub %d", d[9], d[8], d[11], d[10], e->manufacturer,
             e->product, e->high_speed ? "high" : "full", e->hub_ports);
    log_line(line);
#ifdef HAVE_USB_HOST_AUDIO
    snprintf(line, sizeof line, "DAC auto: %s at %ld, resets %d, polls %d",
             a->step, a->tick, a->bus_resets, a->polls);
    log_line(line);
#endif
    log_hex("device descriptor", e->dev, sizeof e->dev);
    log_hex("configuration", e->cfg, e->cfg_len);
    if (nifaces == 0)
        log_line("no HID interface");
}

/* Reads each interface's report descriptor, logs it and finds its input
 * reports. An interface that declares none is still read without an ID. */
static void read_rdescs(void)
{
    for (int i = 0; i < nifaces; i++)
    {
        struct hid_iface *h = &ifaces[i];
        int want = h->rdesc_len ? h->rdesc_len : (int)sizeof rdesc;

        h->rdesc_read = usb_drv_host_control(dev_addr,
                            USB_DIR_IN | USB_RECIP_INTERFACE,
                            USB_REQ_GET_DESCRIPTOR, USB_DT_REPORT << 8,
                            h->num, rdesc, MIN(want, (int)sizeof rdesc));
        if (h->rdesc_read > 0)
        {
            snprintf(line, sizeof line, "IF%d report descriptor", h->num);
            log_hex(line, rdesc, h->rdesc_read);
            parse_rdesc(h, rdesc, h->rdesc_read);
        }
        if (h->nreports == 0)
        {
            h->reports[0].id = 0;
            h->reports[0].len = -1;
            h->nreports = 1;
        }
        snprintf(line, sizeof line, "IF%d: report descriptor %d of %d "
                 "(status %08lx), int IN %02x mps %d interval %d, %d input "
                 "reports, pages %02x", h->num, h->rdesc_read, h->rdesc_len,
                 h->rdesc_read < 0
                     ? (unsigned long)usb_drv_host_last_status() : 0ul,
                 h->ep, h->mps, h->interval, h->nreports, h->pages);
        log_line(line);
    }
}

/* One round of GET_REPORT over every input report still answering */
static void poll_reports(void)
{
    static uint8_t buf[REPORT_MAX];
    char text[2 * REPORT_MAX + 1];

    for (int i = 0; i < nifaces; i++)
    {
        struct hid_iface *h = &ifaces[i];

        for (int r = 0; r < h->nreports; r++)
        {
            struct hid_report *rep = &h->reports[r];
            int want = h->mps > 0 && h->mps <= REPORT_MAX ? h->mps
                                                          : REPORT_MAX;
            int n;

            if (rep->fails >= FAIL_LIMIT)
                continue;
            n = usb_drv_host_control(dev_addr,
                    USB_DIR_IN | USB_TYPE_CLASS | USB_RECIP_INTERFACE,
                    HID_REQ_GET_REPORT, HID_REPORT_INPUT << 8 | rep->id,
                    h->num, buf, want);
            reads++;
            if (n < 0)
            {
                failures++;
                if (++rep->fails == FAIL_LIMIT)
                {
                    snprintf(line, sizeof line, "IF%d id %d: GET_REPORT "
                             "refused, status %08lx; no longer read",
                             h->num, rep->id,
                             (unsigned long)usb_drv_host_last_status());
                    log_line(line);
                }
                continue;
            }
            rep->fails = 0;
            if (n == rep->len && !memcmp(buf, rep->data, n))
                continue;
            memcpy(rep->data, buf, n);
            rep->len = n;
            changes++;
            hex(text, sizeof text, buf, n);
            snprintf(line, sizeof line, "IF%d id %d: %s", h->num, rep->id,
                     text);
            log_line(line);
            snprintf(history[history_next], sizeof history[0], "%ld %s",
                     current_tick, line);
            history_next = (history_next + 1) % HISTORY;
        }
    }
}

static int hid_probe_callback(int btn, struct gui_synclist *lists)
{
    struct usb_drv_host_status st;
    (void)lists;

    usb_drv_host_poll(&st);
    simplelist_reset_lines();
    if (!st.active || !st.connected || usb_host_get_enum()->result != 1)
    {
        simplelist_addline("No device: lost from the port");
        return btn == ACTION_NONE ? ACTION_REDRAW : btn;
    }
    poll_reports();

    simplelist_addline("Press the headset's buttons.");
    simplelist_addline("Written to usb.log in .rockbox/logs");
    if (nifaces == 0)
        simplelist_addline("No HID interface on this device");
    for (int i = 0; i < nifaces; i++)
    {
        const struct hid_iface *h = &ifaces[i];

        simplelist_addline("IF%d: desc %d B, int %02x/%d, pages %02x",
                           h->num, h->rdesc_read, h->ep, h->mps, h->pages);
        for (int r = 0; r < h->nreports; r++)
        {
            const struct hid_report *rep = &h->reports[r];

            hex(line, 40, rep->data, rep->len > 0 ? rep->len : 0);
            simplelist_addline("  id %d: %s", rep->id,
                               rep->fails >= FAIL_LIMIT ? "refused"
                               : rep->len < 0 ? "-" : line);
        }
    }
    simplelist_addline("Reads %u, changes %u, failed %u",
                       reads, changes, failures);
    for (int k = 1; k <= HISTORY; k++)
    {
        const char *s = history[(history_next + HISTORY - k) % HISTORY];

        if (*s)
            simplelist_addline("%s", s);
    }
    return btn == ACTION_NONE ? ACTION_REDRAW : btn;
}

bool hid_probe_screen(void)
{
    const struct usb_drv_host_enum *e = usb_host_get_enum();
    struct usb_drv_host_status st;
    struct simplelist_info info;

    usb_drv_host_poll(&st);
    if (!st.active || !st.connected || e->result != 1)
    {
        splash(HZ*3, "No device: turn on USB DAC Output or USB host probe first");
        return false;
    }

    dev_addr = e->addr;
    reads = changes = failures = 0;
    history_next = 0;
    memset(history, 0, sizeof history);
    find_ifaces(e);
    log_device(e);
    read_rdescs();

    simplelist_info_init(&info, "USB HID Probe", 0, NULL);
    info.action_callback = hid_probe_callback;
    info.scroll_all = true;
    info.timeout = HZ/20;
    return simplelist_show_list(&info);
}

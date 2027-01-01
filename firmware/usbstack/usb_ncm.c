/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 *
 * USB CDC-NCM 1.0: the player as a network adapter, which Windows 10/11,
 * macOS and Linux all bind with no driver installed.
 *
 * Parts, in file order:
 * - descriptors: a communications interface with one interrupt endpoint,
 *   and a data interface whose alternate setting 1 has the bulk pair;
 * - addresses: two locally administered MACs from the serial number, the
 *   host's in the descriptor string and the player's beside it;
 * - receiving: each transfer is one NTB16, unpacked into a ring of frames;
 * - sending: one frame per NTB16, from a ring of ready-built transfers;
 * - control: the class requests and the alternate settings. Selecting
 *   alternate 1 is the host opening the link, answered with the speed and
 *   the connection notifications, without which Windows shows it unplugged.
 *
 * Everything runs on the USB thread, apart from the rx/tx calls, which run
 * on the network thread; the threads are cooperative, so the rings need no
 * lock.
 ****************************************************************************/
#include "string.h"
#include "system.h"
#include "usb_class_driver.h"
#include "usb_core.h"
#include "usb_drv.h"
#include "usb_log.h"
#include "usb_ncm.h"
#include "usb.h"

#define CDC_SUBCLASS_NCM        0x0d
#define CDC_PROTOCOL_NTB        0x01    /* the data interface's */

#define SUBTYPE_HEADER          0x00
#define SUBTYPE_UNION           0x06
#define SUBTYPE_ETHERNET        0x0f
#define SUBTYPE_NCM             0x1a

#define SET_ETHERNET_PACKET_FILTER 0x43
#define GET_NTB_PARAMETERS      0x80
#define GET_NTB_FORMAT          0x83
#define SET_NTB_FORMAT          0x84
#define GET_NTB_INPUT_SIZE      0x85
#define SET_NTB_INPUT_SIZE      0x86

#define NOTIFY_NETWORK_CONNECTION 0x00
#define NOTIFY_SPEED_CHANGE     0x2a

#define NTH16_SIGNATURE         0x484d434e  /* "NCMH" */
#define NDP16_SIGNATURE         0x304d434e  /* "NCM0", no CRC */
#define NTH16_LEN               12
#define NDP16_LEN               16          /* header, one entry, the end */

/* Both ways the smallest NTB Windows accepts, and the frames 4-aligned */
#define NTB_MAX                 2048
#define NTB_ALIGN               4

#define RX_SLOTS                8
#define TX_SLOTS                4
/* An NTB around one frame, with a byte of padding to avoid a zero-length
 * packet; each slot rounded to the cache line */
#define TX_BLOCK_MAX            (NTH16_LEN + NDP16_LEN + USB_NCM_FRAME_MAX + 1)
#define TX_SLOT_SIZE            ((TX_BLOCK_MAX + 31) & ~31)

struct cdc_header_descriptor {
    uint8_t  bFunctionLength;
    uint8_t  bDescriptorType;
    uint8_t  bDescriptorSubtype;
    uint16_t bcdCDC;
} __attribute__((packed));

struct cdc_union_descriptor {
    uint8_t  bFunctionLength;
    uint8_t  bDescriptorType;
    uint8_t  bDescriptorSubtype;
    uint8_t  bControlInterface;
    uint8_t  bSubordinateInterface0;
} __attribute__((packed));

struct cdc_ethernet_descriptor {
    uint8_t  bFunctionLength;
    uint8_t  bDescriptorType;
    uint8_t  bDescriptorSubtype;
    uint8_t  iMACAddress;
    uint32_t bmEthernetStatistics;
    uint16_t wMaxSegmentSize;
    uint16_t wNumberMCFilters;
    uint8_t  bNumberPowerFilters;
} __attribute__((packed));

struct cdc_ncm_descriptor {
    uint8_t  bFunctionLength;
    uint8_t  bDescriptorType;
    uint8_t  bDescriptorSubtype;
    uint16_t bcdNcmVersion;
    uint8_t  bmNetworkCapabilities;
} __attribute__((packed));

struct ntb_parameters {
    uint16_t wLength;
    uint16_t bmNtbFormatsSupported;
    uint32_t dwNtbInMaxSize;
    uint16_t wNdpInDivisor;
    uint16_t wNdpInPayloadRemainder;
    uint16_t wNdpInAlignment;
    uint16_t wReserved;
    uint32_t dwNtbOutMaxSize;
    uint16_t wNdpOutDivisor;
    uint16_t wNdpOutPayloadRemainder;
    uint16_t wNdpOutAlignment;
    uint16_t wNtbOutMaxDatagrams;
} __attribute__((packed));

static struct usb_interface_assoc_descriptor association_descriptor =
{
    .bLength            = sizeof(struct usb_interface_assoc_descriptor),
    .bDescriptorType    = USB_DT_INTERFACE_ASSOCIATION,
    .bInterfaceCount    = 2,
    .bFunctionClass     = USB_CLASS_COMM,
    .bFunctionSubClass  = CDC_SUBCLASS_NCM,
};

static struct usb_interface_descriptor control_interface_descriptor =
{
    .bLength            = sizeof(struct usb_interface_descriptor),
    .bDescriptorType    = USB_DT_INTERFACE,
    .bNumEndpoints      = 1,
    .bInterfaceClass    = USB_CLASS_COMM,
    .bInterfaceSubClass = CDC_SUBCLASS_NCM,
};

static const struct cdc_header_descriptor header_descriptor =
{
    .bFunctionLength    = sizeof(struct cdc_header_descriptor),
    .bDescriptorType    = USB_DT_CS_INTERFACE,
    .bDescriptorSubtype = SUBTYPE_HEADER,
    .bcdCDC             = 0x0110,
};

static struct cdc_union_descriptor union_descriptor =
{
    .bFunctionLength    = sizeof(struct cdc_union_descriptor),
    .bDescriptorType    = USB_DT_CS_INTERFACE,
    .bDescriptorSubtype = SUBTYPE_UNION,
};

static const struct cdc_ethernet_descriptor ethernet_descriptor =
{
    .bFunctionLength    = sizeof(struct cdc_ethernet_descriptor),
    .bDescriptorType    = USB_DT_CS_INTERFACE,
    .bDescriptorSubtype = SUBTYPE_ETHERNET,
    .iMACAddress        = USB_STRING_INDEX_NCM_MAC,
    .wMaxSegmentSize    = USB_NCM_FRAME_MAX,
};

static const struct cdc_ncm_descriptor ncm_descriptor =
{
    .bFunctionLength    = sizeof(struct cdc_ncm_descriptor),
    .bDescriptorType    = USB_DT_CS_INTERFACE,
    .bDescriptorSubtype = SUBTYPE_NCM,
    .bcdNcmVersion      = 0x0100,
};

static struct usb_interface_descriptor data_interface_descriptor =
{
    .bLength            = sizeof(struct usb_interface_descriptor),
    .bDescriptorType    = USB_DT_INTERFACE,
    .bInterfaceClass    = USB_CLASS_CDC_DATA,
    .bInterfaceProtocol = CDC_PROTOCOL_NTB,
};

static struct usb_endpoint_descriptor endpoint_descriptor =
{
    .bLength            = sizeof(struct usb_endpoint_descriptor),
    .bDescriptorType    = USB_DT_ENDPOINT,
};

static const struct ntb_parameters ntb_parameters =
{
    .wLength                 = sizeof(struct ntb_parameters),
    .bmNtbFormatsSupported   = 1,           /* NTB16 only */
    .dwNtbInMaxSize          = NTB_MAX,
    .wNdpInDivisor           = NTB_ALIGN,
    .wNdpInAlignment         = NTB_ALIGN,
    .dwNtbOutMaxSize         = NTB_MAX,
    .wNdpOutDivisor          = NTB_ALIGN,
    .wNdpOutAlignment        = NTB_ALIGN,
};

static struct usb_class_driver_ep_allocation ep_allocs[3] = {
    {.type = USB_ENDPOINT_XFER_INT, .dir = DIR_IN, .optional = false, .mps = 16},
    {.type = USB_ENDPOINT_XFER_BULK, .dir = DIR_IN, .optional = false, .mps = -1},
    {.type = USB_ENDPOINT_XFER_BULK, .dir = DIR_OUT, .optional = false, .mps = -1},
};

#define EP_INT (ep_allocs[0].ep)
#define EP_IN  (ep_allocs[1].ep)
#define EP_OUT (ep_allocs[2].ep)

static int control_interface, data_interface;
static int data_alt;
static bool link_up;
static void (*notify_cb)(void);

/* The frame buffers. PortalPlayer puts USB buffers in IRAM, which has no
 * room for these: there they are in SDRAM, used through the uncached alias
 * as usb_storage's are. */
#ifdef CPU_PP
#define NCM_DMA_ATTR    __attribute__((aligned(32)))
#define NCM_DMA(buf)    UNCACHED_ADDR(&(buf)[0])
#else
#define NCM_DMA_ATTR    USB_DEVBSS_ATTR __attribute__((aligned(32)))
#define NCM_DMA(buf)    (&(buf)[0])
#endif

static unsigned char rx_ntb_mem[NTB_MAX] NCM_DMA_ATTR;
#define rx_ntb          NCM_DMA(rx_ntb_mem)
static bool rx_primed;
static uint8_t rx_frame[RX_SLOTS][USB_NCM_FRAME_MAX];
static uint16_t rx_len[RX_SLOTS];
static volatile unsigned rx_head, rx_tail;  /* head written, tail read */
static unsigned long rx_dropped;

static unsigned char tx_ntb_mem[TX_SLOTS][TX_SLOT_SIZE] NCM_DMA_ATTR;
#define tx_ntb          NCM_DMA(tx_ntb_mem)
static uint16_t tx_len[TX_SLOTS];
static volatile unsigned tx_head, tx_tail;  /* head queued, tail in flight */
static bool tx_busy;
static uint16_t tx_sequence;

/* The two notifications, sent one after the other on the interrupt pipe */
static unsigned char notification[16]
    USB_DEVBSS_ATTR __attribute__((aligned(32)));
static int notify_step;
/* Frames go out once the host has sent one, or a second after the link
 * opens: one sent while the host is still taking in the connection
 * notification makes macOS abort its reads and close the interface */
static bool tx_open;
static struct timeout tx_open_tmo;

static int bulk_mps(void)
{
    return usb_drv_port_speed() ? 512 : 64;
}

/* Addresses */

/* The host's address, 02 for locally administered, then the serial number
 * hashed (FNV-1a), so the host keeps one adapter across plugs. The player's
 * differs in the last bit. */
static void host_mac(uint8_t mac[6])
{
    const struct usb_string_descriptor *s = usb_core_serial_string();
    const uint8_t *p = (const uint8_t *)s->wString;
    uint32_t h = 2166136261u;
    int i;

    for(i = 0; i < s->bLength - 2; i++)
        h = (h ^ p[i]) * 16777619u;

    mac[0] = 0x02;
    mac[1] = 0x50;                          /* 'P' */
    mac[2] = h >> 24;
    mac[3] = h >> 16;
    mac[4] = h >> 8;
    mac[5] = h & 0xfe;
}

void usb_ncm_device_mac(uint8_t mac[6])
{
    host_mac(mac);
    mac[5] |= 1;
}

const struct usb_string_descriptor *usb_ncm_mac_string(void)
{
    static struct usb_string_descriptor s =
        USB_STRING_INITIALIZER(u"000000000000");
    static const char hex[] = "0123456789ABCDEF";
    uint8_t mac[6];
    int i;

    host_mac(mac);
    for(i = 0; i < 6; i++) {
        s.wString[2 * i] = hex[mac[i] >> 4];
        s.wString[2 * i + 1] = hex[mac[i] & 15];
    }
    return &s;
}

/* Receiving */

static void rx_prime(void)
{
    if(!rx_primed && link_up) {
        int rc = usb_drv_recv_nonblocking(EP_OUT, rx_ntb, NTB_MAX);

        rx_primed = rc >= 0;
        if(rc < 0)
            usb_log(USB_LOG_NCM, USB_LOG_NCM_RX_FAIL, 1, rc, 0);
    }
}

static void rx_frame_in(const uint8_t *frame, int len)
{
    usb_log(USB_LOG_NCM, USB_LOG_NCM_RX, len, frame[12] << 8 | frame[13],
            rx_dropped);
    if(!notify_cb || rx_head - rx_tail >= RX_SLOTS) {
        rx_dropped++;
        return;
    }
    memcpy(rx_frame[rx_head % RX_SLOTS], frame, len);
    rx_len[rx_head % RX_SLOTS] = len;
    rx_head++;
}

/* Each NDP lists datagrams as index and length pairs up to a zero pair; NDPs
 * chain through wNextNdpIndex. Anything out of the transfer's bounds ends
 * the parse, keeping what came before it. */
static void rx_ntb_in(int length)
{
    const uint8_t *p = rx_ntb;
    unsigned block, ndp;
    int ndps;

    tx_open = true;

    if(length < NTH16_LEN || load_le32(p) != NTH16_SIGNATURE
       || load_le16(p + 4) != NTH16_LEN) {
        usb_log(USB_LOG_NCM, USB_LOG_NCM_BAD, 1, length, 0);
        return;
    }
    block = MIN(load_le16(p + 8), (unsigned)length);
    ndp = load_le16(p + 10);

    for(ndps = 0; ndp != 0 && ndps < 8; ndps++) {
        unsigned ndp_len, at;

        if(ndp % NTB_ALIGN || ndp + 8 > block
           || load_le32(p + ndp) != NDP16_SIGNATURE) {
            usb_log(USB_LOG_NCM, USB_LOG_NCM_BAD, 2, length, ndp);
            return;
        }
        ndp_len = load_le16(p + ndp + 4);
        if(ndp_len < NDP16_LEN || ndp + ndp_len > block) {
            usb_log(USB_LOG_NCM, USB_LOG_NCM_BAD, 3, length, ndp_len);
            return;
        }
        for(at = ndp + 8; at + 4 <= ndp + ndp_len; at += 4) {
            unsigned index = load_le16(p + at), len = load_le16(p + at + 2);

            if(index == 0 || len == 0)
                break;
            if(len < 14 || len > USB_NCM_FRAME_MAX || index + len > block) {
                usb_log(USB_LOG_NCM, USB_LOG_NCM_BAD, 4, index, len);
                break;
            }
            rx_frame_in(p + index, len);
        }
        ndp = load_le16(p + ndp + 6);
    }
}

int usb_ncm_rx_get(const uint8_t **frame)
{
    if(rx_head == rx_tail)
        return 0;
    *frame = rx_frame[rx_tail % RX_SLOTS];
    return rx_len[rx_tail % RX_SLOTS];
}

void usb_ncm_rx_done(void)
{
    if(rx_head != rx_tail)
        rx_tail++;
}

/* Sending */

/* Called from threads and from the tick (tx_open_cb()), so tx_busy is
 * tested and taken with interrupts off: a slot goes to the driver once */
static void tx_start(void)
{
    unsigned slot;
    int oldlevel = disable_irq_save();

    if(tx_busy || tx_head == tx_tail || !link_up || !tx_open) {
        restore_irq(oldlevel);
        return;
    }
    slot = tx_tail % TX_SLOTS;
    tx_busy = true;
    restore_irq(oldlevel);
    usb_drv_send_nonblocking(EP_IN, tx_ntb[slot], tx_len[slot]);
}

bool usb_ncm_tx(const void *frame, int len)
{
    uint8_t *p;
    int block;

    if(!link_up || len < 14 || len > USB_NCM_FRAME_MAX
       || tx_head - tx_tail >= TX_SLOTS)
        return false;

    /* The frame follows the NTH and the NDP at 28, a multiple of 4. A block
     * of a whole number of packets would need a zero-length packet after
     * it; a byte of padding makes the last one short instead. */
    p = tx_ntb[tx_head % TX_SLOTS];
    block = NTH16_LEN + NDP16_LEN + len;
    if(block % bulk_mps() == 0)
        p[block++] = 0;

    store_le32(p, NTH16_SIGNATURE);
    store_le16(p + 4, NTH16_LEN);
    store_le16(p + 6, tx_sequence++);
    store_le16(p + 8, block);
    store_le16(p + 10, NTH16_LEN);
    store_le32(p + 12, NDP16_SIGNATURE);
    store_le16(p + 16, NDP16_LEN);
    store_le16(p + 18, 0);
    store_le16(p + 20, NTH16_LEN + NDP16_LEN);
    store_le16(p + 22, len);
    store_le32(p + 24, 0);
    memcpy(p + NTH16_LEN + NDP16_LEN, frame, len);
    tx_len[tx_head % TX_SLOTS] = block;
    tx_head++;

    tx_start();
    return true;
}

/* Control */

static void notify_send(void)
{
    uint32_t bps = usb_drv_port_speed() ? 480000000 : 12000000;

    notification[0] = USB_DIR_IN | USB_TYPE_CLASS | USB_RECIP_INTERFACE;
    store_le16(notification + 4, control_interface);
    if(notify_step == 0) {
        notification[1] = NOTIFY_SPEED_CHANGE;
        store_le16(notification + 2, 0);
        store_le16(notification + 6, 8);
        store_le32(notification + 8, bps);       /* downstream */
        store_le32(notification + 12, bps);      /* upstream */
        usb_drv_send_nonblocking(EP_INT, notification, 16);
    } else if(notify_step == 1) {
        notification[1] = NOTIFY_NETWORK_CONNECTION;
        store_le16(notification + 2, link_up);
        store_le16(notification + 6, 0);
        usb_drv_send_nonblocking(EP_INT, notification, 8);
    }
}

/* Drops the frames queued either way. A transfer already with the
 * controller keeps its slot: rx_primed and tx_busy clear when it completes,
 * or at the next configuration, which resets the endpoints. */
static void link_flush(void)
{
    rx_head = rx_tail;
    tx_head = tx_tail + (tx_busy ? 1 : 0);
    notify_step = 2;
}

static void link_reset(void)
{
    link_up = false;
    rx_primed = false;
    tx_busy = false;
    link_flush();
}

static int tx_open_cb(struct timeout *tmo)
{
    (void)tmo;
    tx_open = true;
    tx_start();
    return 0;
}

static void link_set(bool up)
{
    if(up == link_up)
        return;
    if(!up)
        link_flush();
    else
        usb_connect_heard(USB_HEARD_NETWORK);
    link_up = up;
    usb_log(USB_LOG_NCM, USB_LOG_NCM_LINK, up, usb_drv_port_speed(), 0);
    if(up) {
#ifdef CPU_PP
        /* Lines of the frame buffers the cache holds dirty, from zeroing
         * them at boot, would land on frames written uncached */
        commit_discard_dcache();
#endif
        rx_prime();
        notify_step = 0;
        tx_open = false;
        timeout_register(&tx_open_tmo, tx_open_cb, HZ, 0);
        notify_send();
    }
    if(notify_cb)
        notify_cb();
}

bool usb_ncm_link_up(void)
{
    return link_up;
}

void usb_ncm_set_notify(void (*notify)(void))
{
    notify_cb = notify;
}

static int usb_ncm_set_first_interface(int interface)
{
    control_interface = interface;
    data_interface = interface + 1;
    return interface + 2;
}

static int usb_ncm_get_config_descriptor(unsigned char *dest,
                                         int max_packet_size)
{
    unsigned char *orig_dest = dest;

    association_descriptor.bFirstInterface        = control_interface;
    control_interface_descriptor.bInterfaceNumber = control_interface;
    union_descriptor.bControlInterface            = control_interface;
    union_descriptor.bSubordinateInterface0       = data_interface;
    data_interface_descriptor.bInterfaceNumber    = data_interface;

    PACK_DATA(&dest, association_descriptor);
    PACK_DATA(&dest, control_interface_descriptor);
    PACK_DATA(&dest, header_descriptor);
    PACK_DATA(&dest, union_descriptor);
    PACK_DATA(&dest, ethernet_descriptor);
    PACK_DATA(&dest, ncm_descriptor);

    /* bInterval: 2^(9-1) microframes, or 32 frames, both 32 ms */
    endpoint_descriptor.bEndpointAddress = EP_INT;
    endpoint_descriptor.bmAttributes     = USB_ENDPOINT_XFER_INT;
    endpoint_descriptor.wMaxPacketSize   = 16;
    endpoint_descriptor.bInterval        = max_packet_size == 512 ? 9 : 32;
    PACK_DATA(&dest, endpoint_descriptor);

    /* Alternate 0 has no endpoints: the link is down until the host
     * selects alternate 1 */
    data_interface_descriptor.bAlternateSetting = 0;
    data_interface_descriptor.bNumEndpoints     = 0;
    PACK_DATA(&dest, data_interface_descriptor);
    data_interface_descriptor.bAlternateSetting = 1;
    data_interface_descriptor.bNumEndpoints     = 2;
    PACK_DATA(&dest, data_interface_descriptor);

    endpoint_descriptor.bEndpointAddress = EP_IN;
    endpoint_descriptor.bmAttributes     = USB_ENDPOINT_XFER_BULK;
    endpoint_descriptor.wMaxPacketSize   = max_packet_size;
    endpoint_descriptor.bInterval        = 0;
    PACK_DATA(&dest, endpoint_descriptor);
    endpoint_descriptor.bEndpointAddress = EP_OUT;
    PACK_DATA(&dest, endpoint_descriptor);

    return dest - orig_dest;
}

static bool usb_ncm_control_request(struct usb_ctrlrequest *req,
                                    uint8_t *reqdata, size_t reqdata_size)
{
    bool handled = true;

    if(req->wIndex != control_interface
       || (req->bRequestType & USB_TYPE_MASK) != USB_TYPE_CLASS)
        return false;

    switch(req->bRequest) {
    /* Answers are written into reqdata, the core's buffer, which every
     * controller can read: on PortalPlayer, data elsewhere in SDRAM is at a
     * cached address the controller does not see */
    case GET_NTB_PARAMETERS:
        if(reqdata_size < sizeof(ntb_parameters))
            return false;
        memcpy(reqdata, &ntb_parameters, sizeof(ntb_parameters));
        usb_core_control_response(USB_CONTROL_ACK, reqdata,
                                  MIN(req->wLength, sizeof(ntb_parameters)));
        break;
    case GET_NTB_FORMAT:
        store_le16(reqdata, 0);                  /* NTB16 */
        usb_core_control_response(USB_CONTROL_ACK, reqdata,
                                  MIN(req->wLength, 2));
        break;
    case GET_NTB_INPUT_SIZE:
        store_le32(reqdata, NTB_MAX);
        usb_core_control_response(USB_CONTROL_ACK, reqdata,
                                  MIN(req->wLength, 4));
        break;
    case SET_NTB_FORMAT:
        handled = req->wValue == 0;
        break;
    case SET_NTB_INPUT_SIZE:
        /* One frame per NTB: any size that holds one will do */
        handled = req->wLength >= 4 && load_le32(reqdata) >= TX_BLOCK_MAX;
        break;
    case SET_ETHERNET_PACKET_FILTER:
        break;                              /* every frame is for the stack */
    default:
        handled = false;
        break;
    }

    if(handled && (req->bRequestType & USB_DIR_IN) == 0)
        usb_core_control_response(USB_CONTROL_ACK, NULL, 0);
    usb_log(USB_LOG_NCM, USB_LOG_NCM_REQUEST, req->bRequest, req->wValue,
            handled);
    return handled;
}

static int usb_ncm_set_interface(int interface, int alt)
{
    if(interface == control_interface)
        return alt == 0 ? 0 : -1;
    if(interface != data_interface || alt > 1)
        return -1;
    data_alt = alt;
#ifdef CPU_PP
    /* SET_INTERFACE starts the host's bulk pipes at DATA0, so ours do too:
     * left where they were, every packet either way is taken as a repeat
     * and dropped */
    usb_drv_stall(EP_IN, false, true);
    usb_drv_stall(EP_OUT, false, false);
#endif
    link_set(alt == 1);
    return 0;
}

static int usb_ncm_get_interface(int interface)
{
    if(interface == control_interface)
        return 0;
    return interface == data_interface ? data_alt : -1;
}

static void usb_ncm_transfer_complete(int ep, int dir, int status, int length)
{
    if(ep == EP_NUM(EP_OUT) && dir == USB_DIR_OUT) {
        rx_primed = false;
        if(status == 0) {
            unsigned before = rx_head;

            rx_ntb_in(length);
            if(rx_head != before && notify_cb)
                notify_cb();
            tx_start();

        } else {
            usb_log(USB_LOG_NCM, USB_LOG_NCM_RX_FAIL, 0, status, length);
        }
        rx_prime();
    } else if(ep == EP_NUM(EP_IN) && dir == USB_DIR_IN) {
        usb_log(USB_LOG_NCM, USB_LOG_NCM_TX, length, status, 0);
        if(tx_busy) {
            tx_busy = false;
            tx_tail++;
        }
        tx_start();
    } else if(ep == EP_NUM(EP_INT) && dir == USB_DIR_IN) {
        usb_log(USB_LOG_NCM, USB_LOG_NCM_NOTIFY, notify_step, status, length);
        if(++notify_step < 2)
            notify_send();
    }
}

static int usb_ncm_init_connection(void)
{
    data_alt = 0;
    link_reset();
    return 0;
}

static void usb_ncm_init(void)
{
    data_alt = 0;
    link_reset();
}

static void usb_ncm_disconnect(void)
{
    data_alt = 0;
    if(link_up)
        link_set(false);
}

struct usb_class_driver usb_cdrv_ncm = {
    .needs_exclusive_storage = false,
    /* PortalPlayer's controller loses transfers while the clock changes,
     * and at the unboosted clock: boosted for the whole session, as the
     * disk is. Elsewhere the network thread boosts on traffic. */
#ifdef CPU_PP
    .needs_cpu_boost = true,
#else
    .needs_cpu_boost = false,
#endif
    .config = 1,
    .ep_allocs_size = ARRAYLEN(ep_allocs),
    .ep_allocs = ep_allocs,
    .set_first_interface = usb_ncm_set_first_interface,
    .get_config_descriptor = usb_ncm_get_config_descriptor,
    .init_connection = usb_ncm_init_connection,
    .init = usb_ncm_init,
    .disconnect = usb_ncm_disconnect,
    .transfer_complete = usb_ncm_transfer_complete,
    .control_request = usb_ncm_control_request,
    .set_interface = usb_ncm_set_interface,
    .get_interface = usb_ncm_get_interface,
};

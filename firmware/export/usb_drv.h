/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2007 by Björn Stenberg
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 *
 ****************************************************************************/
#ifndef _USB_DRV_H
#define _USB_DRV_H
#include "usb_ch9.h"
#include "kernel.h"

#ifdef HAVE_USB_CHARGER_DETECTION
/* Cached hardware-detected budget in mA; zero means no recognized charger.
 * Must be nonblocking and safe to call with IRQs disabled. */
int usb_drv_charger_current(void);
#endif

/** USB initialisation flow:
 * usb_init()
 *    -> usb_init_device()
 *       -> [soc specific one-time init]
 *       -> usb_drv_startup()
 * .....
 * [USB is plugged]
 * usb_enable(true)
 *    -> soc specific controller/clock init
 *    -> usb_core_init()
 *       -> usb_drv_init()
 *          -> usb_drv_int_enable(true)  [only if controller needs soc specific code for interrupt]
 *       -> for each usb driver, driver.init()
 * #ifdef USB_DETECT_BY_REQUEST
 *   [rockbox waits until first control request before proceeding]
 * #endif
 * [rockbox decides which usb drivers to enable, based on user preference and buttons]
 * -> if not exclusive mode, usb_attach()
 * -> if exclusive mode, usb_attach() call be called at any point starting from now
 *    (but after threads have acked usb mode and disk have been unmounted)
 * for each enabled driver
 *    -> driver.request_endpoints()
 *    -> driver.set_first_interface()
 * [usb controller/core start answering requests]
 * .....
 * [USB is unplugged]
 * usb_enable(false)
 *    -> usb_core_exit()
 *       -> for each enabled usb driver, driver.disconnect()
 *       -> usb_drv_exit()
 *          -> usb_drv_int_enable(false)  [ditto]
 *    -> soc specific controller/clock deinit */

/* endpoint allocation:
 * there are two ways to implement endpoint allocation.
 * 1. define usb_drv_ep_specs and usb_drv_ep_specs_flags in the driver.
 *    this is the simplest option when the types accepted by each endpoint are mutually independent.
 *    these variables are set only once during driver initialization and should not be modified afterward.
 * 2. define usb_drv_ep_alloc_ctx and implement usb_drv_ep_reset_alloc_ctx and usb_drv_ep_allocate in the driver.
 *    if the available endpoint types change based on allocation status,
 *    these functions can be overridden to allow the driver to track the endpoint state.
 * */

#ifndef usb_drv_ep_alloc_ctx
/* option 1 */
#define USB_ENDPOINT_TYPE_ANY  (-1)
#define USB_ENDPOINT_TYPE_NONE (-2)
struct usb_drv_ep_spec {
    int8_t type[2]; /* USB_ENDPOINT_TYPE_{ANY,NONE} USB_ENDPOINT_XFER_* */
};
extern struct usb_drv_ep_spec usb_drv_ep_specs[USB_NUM_ENDPOINTS];

#define USB_ENDPOINT_SPEC_FORCE_IO_TYPE_MATCH (1 << 0)
#define USB_ENDPOINT_SPEC_IO_EXCLUSIVE        (1 << 1)
extern uint8_t usb_drv_ep_specs_flags;

struct usb_drv_ep_alloc_ctx {
    int8_t type[USB_NUM_ENDPOINTS][2];
    int max_packet_size[USB_NUM_ENDPOINTS][2];
};
#else
/* option 2 */
void usb_drv_ep_reset_alloc_ctx(struct usb_drv_ep_alloc_ctx* ctx);
bool usb_drv_ep_allocate(struct usb_drv_ep_alloc_ctx* ctx, int ep, int type, int max_packet_size);
#endif

void usb_drv_ep_init(const struct usb_drv_ep_alloc_ctx* ctx, int ep);
void usb_drv_ep_deinit(const struct usb_drv_ep_alloc_ctx* ctx, int ep);

/* one-time initialisation of the USB driver */
void usb_drv_startup(void);
void usb_drv_int_enable(bool enable); /* Target implemented */
/* enable and initialise the USB controller */
void usb_drv_init(void);
/* stop and disable and the USB controller */
void usb_drv_exit(void);
void usb_drv_int(void); /* Call from target INT handler */
void usb_drv_stall(int endpoint, bool stall,bool in);
bool usb_drv_stalled(int endpoint,bool in);
int usb_drv_send(int endpoint, void* ptr, int length);
int usb_drv_send_nonblocking(int endpoint, void* ptr, int length);
int usb_drv_recv_blocking(int endpoint, void* ptr, int length);
int usb_drv_recv_nonblocking(int endpoint, void* ptr, int length);
/* SET_ADDRESS is owned by the driver, including its status stage. */
static inline bool usb_drv_is_set_address(const struct usb_ctrlrequest *req)
{
    return req->bRequestType == (USB_TYPE_STANDARD | USB_RECIP_DEVICE) &&
           req->bRequest == USB_REQ_SET_ADDRESS;
}
/* Drivers that define USB_HAS_RESET_ENDPOINT (config.h): abort the transfer
 * pending on one direction of one endpoint and flush its FIFO, without
 * reporting a completion. A host's STALL and the data toggle are kept (the
 * mass storage reset relies on that, BOT 3.1). send is true for IN. */
void usb_drv_reset_endpoint(int endpoint, bool send);
bool usb_drv_powered(void);
int usb_drv_port_speed(void);
void usb_drv_cancel_all_transfers(void);
void usb_drv_set_test_mode(int mode);
bool usb_drv_connected(void);

/* The controller's own capability registers, raw, and whether they say it
 * can be a USB host. Read once in usb_drv_init(), the only time the
 * controller is known to be clocked, so nregs is 0 until the first cable
 * insertion since boot. */
struct usb_drv_hw_info {
    int nregs;
    bool host_capable;
    int host_units;         /* ARC: root ports; DesignWare: host channels */
    struct {
        const char *name;
        uint32_t val;
    } regs[4];
};
const struct usb_drv_hw_info *usb_drv_get_hw_info(void);

/* The host probe: the controller as a USB host to one device on its root
 * port. The target's usb_host_probe_enable() clocks the controller and
 * calls the driver's start and stop; only the USB thread calls it, and only
 * with the device stack disabled. usb_drv_host_poll() may be called from any
 * thread; it resets a newly connected device once, holding the driver's lock
 * through the reset so the probe cannot be stopped under it. The poll,
 * usb_drv_host_control(), start and stop all take that lock, and the first
 * two sleep through their waits, so none may run in an interrupt. */
struct usb_drv_host_status {
    bool active;
    bool host_mode;         /* the controller reports itself a host */
    bool vbus;
    bool connected;
    bool enabled;
    int line;               /* 0 SE0, 1 J, 2 K, 3 SE1 */
    const char *speed;
    int resets;
    int nregs;
    struct {
        const char *name;
        uint32_t val;
    } regs[4];
};
/* What enumerating the device found. usb_drv_host_poll() runs
 * usb_host_enumerate() once, after the reset that enables the port. The
 * enumeration itself is shared (usbstack/usb_host.c), over
 * usb_drv_host_control(). A hub on the port is enumerated at address 1 and
 * the first device on its ports at address 2; everything but the hub_*
 * fields then describes that device. A full-speed device behind a
 * high-speed hub is reached through the hub's transaction translator. */
struct usb_drv_host_enum {
    int result;             /* 0 not run, 1 done, -1 failed at step */
    const char *step;       /* the request that failed */
    uint32_t token;         /* its transfer status, raw */
    int addr;               /* the device's address */
    bool high_speed;        /* the device's own speed, not the port's */
    uint8_t dev[18];
    int cfg_total;          /* wTotalLength; cfg_len is less if truncated */
    int cfg_len;
    const uint8_t *cfg;
    char manufacturer[32];
    char product[32];
    int hub_ports;          /* 0: no hub */
    int hub_port;           /* the port the device is on */
    uint16_t hub_vid, hub_pid;
    int hub_tt;             /* bDeviceProtocol: 1 one translator, 2 many */
};
const struct usb_drv_host_enum *usb_host_get_enum(void);
void usb_host_enumerate(void);
void usb_host_enum_clear(void);
/* Whether a device behind a hub is still on its port; true with no hub */
bool usb_host_hub_device_present(void);

/* A control transfer to endpoint 0 of a high- or full-speed device. Returns
 * the data-stage byte count, or -1; usb_drv_host_last_status() then holds
 * the controller's raw status for the stage that failed. */
int usb_drv_host_control(int addr, int reqtype, int req, int value,
                         int index, void *data, int len);
uint32_t usb_drv_host_last_status(void);
/* How transfers to the device at addr reach it, set before the first:
 * endpoint 0's packet size (64 until the device descriptor says otherwise;
 * one too large ends an IN stage at the device's first packet), its speed,
 * and for a full-speed device behind a high-speed hub, that hub's address
 * and the port it is on. tt_hub is 0 for a device on the player's own
 * port. Addresses run to USB_DRV_HOST_ADDRS - 1. */
#define USB_DRV_HOST_ADDRS 3
struct usb_drv_host_route {
    int mps;
    bool high_speed;
    int tt_hub, tt_port;
};
void usb_drv_host_set_route(int addr, const struct usb_drv_host_route *r);
/* Whether the player's own port runs at high speed */
bool usb_drv_host_high_speed(void);

/* An isochronous OUT stream with an optional feedback IN endpoint. fill()
 * runs from an interrupt (the tick on ARC, start of microframe on
 * DesignWare) and writes frames sample frames to dst; the count follows the
 * feedback, or nominal without it. begin(), if given, runs first each time
 * and returning false skips that refill. lost(), if given, runs once from the interrupt
 * when the device disconnects; the stream stops refilling but stays running
 * until stopped. */
struct usb_drv_host_iso {
    int addr;
    int ep_out, mps_out, interval_out;  /* in (micro)frames, 1-8 */
    int ep_fb, mps_fb, interval_fb;     /* ep_fb 0: no feedback */
    int frame_bytes;                    /* one sample frame, all channels */
    uint32_t nominal;                   /* samples per (micro)frame, 16.16 */
    bool (*begin)(void);
    void (*fill)(uint8_t *dst, int frames);
    void (*lost)(void);
};
struct usb_drv_host_iso_stats {
    bool running;
    bool lost;              /* the device disconnected */
    uint32_t feedback;      /* in use, samples per (micro)frame, 16.16 */
    uint32_t fb_raw;        /* last value received */
    unsigned fb_ok, fb_bad;
    unsigned frames;        /* frames queued, OUT packets on DesignWare */
    unsigned underruns;     /* times the refill fell behind the controller */
    unsigned errors;        /* transactions completed with an error bit */
};
bool usb_drv_host_iso_start(const struct usb_drv_host_iso *iso);
void usb_drv_host_iso_stop(void);
/* A new sample rate: feedback restarts from this 16.16 nominal. */
void usb_drv_host_iso_set_nominal(uint32_t nominal);
/* The most bytes the controller sends in one OUT packet to a device of
 * this speed at this interval */
int usb_drv_host_iso_max_packet(bool high_speed, int interval_out);
void usb_drv_host_iso_get_stats(struct usb_drv_host_iso_stats *st);

#ifdef HAVE_USB_HOST_HID
/* An interrupt IN endpoint, polled from the isochronous stream's interrupt
 * and so only while that stream runs: stopping the stream pauses it, with
 * report(NULL, 0), and starting the stream again goes on polling.
 * interval is in the device's own (micro)frames: microframes for a
 * high-speed device, frames for a full-speed one. report() runs from the
 * interrupt with each packet the device sends, and with NULL, 0 when a
 * packet may have been lost. */
struct usb_drv_host_intr {
    int addr, ep, mps, interval;
    void (*report)(const uint8_t *data, int len);
};
bool usb_drv_host_intr_start(const struct usb_drv_host_intr *intr);
void usb_drv_host_intr_stop(void);
#endif

void usb_drv_host_start(void);
void usb_drv_host_stop(void);
void usb_drv_host_poll(struct usb_drv_host_status *st);

#ifdef USB_HAS_ISOCHRONOUS
/* returns the last received frame number (the 11-bit number contained in the last SOF):
 * - full-speed: the host sends one SOF every 1ms (so 1000 SOF/s)
 * - high-speed: the hosts sends one SOF every 125us but each consecutive 8 SOF have the same frame
 *   number
 * thus in all mode, the frame number can be interpreted as the current millisecond *in USB time*. */
int usb_drv_get_frame_number(void);
#endif

#if CONFIG_USBOTG == USBOTG_DESIGNWARE
/* Searches again for the microframe parity of a high-speed isochronous IN
 * packet the host has not taken since the last call. Call it about every
 * 100 ms while a stream is on: a host can switch one on long before it
 * reads it. */
void usb_drv_iso_in_retry(void);
#endif

/* batched request api is for workloads that perform very high-frequency,
 * performance-sensitive isochronous transactions continuously.
 * this api allows multiple transaction requests to be buffered in udc driver.
 * so that it can maximize the controller's performance. */

/* called when usb system requires more buffer */
typedef void(*usb_drv_batch_get_more)(const void** ptr, size_t* len);

/* prepare request queue */
int usb_drv_batch_init(int ep, usb_drv_batch_get_more get_more);
/* destroy request queue */
int usb_drv_batch_deinit(void);
/* start processing */
int usb_drv_batch_start(void);
/* stop processing */
int usb_drv_batch_stop(void);
/* since the last call: times every queued packet had gone out before the
 * queue was refilled (always 0 where only one packet is queued), packets
 * the controller finished with an error, and of those, how many it could
 * not read from memory in time (0 where it does not say) */
void usb_drv_batch_take_counts(uint32_t *ran_empty, uint32_t *failed,
                               uint32_t *buffer_errors);

/* USB_STRING_INITIALIZER(u"Example String") */
#define USB_STRING_INITIALIZER(S) { \
    sizeof(struct usb_string_descriptor) + sizeof(S) - sizeof(*S), \
    USB_DT_STRING, \
    S \
}

#endif /* _USB_DRV_H */

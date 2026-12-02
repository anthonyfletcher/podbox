#pragma once
#include <stddef.h>
#include <stdint.h>

#include "bool.h"
#include "notification.h"
#include "platform.h"

struct IAPContext;
struct IAPSpan;

typedef IAPBool (*IAPOnSendComplete)(struct IAPContext* ctx);

struct IAPOpts {
    /* indicate usb transport is highspeed */
    IAPBool usb_highspeed : 1;
    /* needed to support some accessories which don't set correct hid report id */
    IAPBool ignore_hid_report_id : 1;
    /* limit packet size while sending artworks for stability */
    IAPBool artwork_single_report : 1;
    /* dump each packets */
    IAPBool enable_packet_dump : 1;
};

struct IAPContextButtons {
    IAPBool play_pause : 1;
    IAPBool volume_up : 1;
    IAPBool volume_down : 1;
    IAPBool next_track : 1;
    IAPBool prev_track : 1;
    IAPBool next_album : 1;
    IAPBool prev_album : 1;
    IAPBool stop : 1;
    IAPBool play : 1;
    IAPBool pause : 1;
    IAPBool mute_toggle : 1;
    IAPBool next_chapter : 1;
    IAPBool prev_chapter : 1;
    IAPBool next_playlist : 1;
    IAPBool prev_playlist : 1;
    IAPBool shuffle_advance : 1;
    IAPBool repeat_advance : 1;
};

struct IAPActiveEvent;

struct IAPRemoteButtons {
    struct IAPContextButtons buttons;
    uint32_t                 held_since;
    uint32_t                 last_packet;
    int8_t                   direction;
    IAPBool                  seeking;
    IAPBool                  active;
};

typedef IAPBool (*IAPActiveEventReadyCallback)(struct IAPContext* ctx, struct IAPActiveEvent* event);

struct IAPActiveEvent {
    IAPActiveEventReadyCallback callback;
    union {
        uint32_t sampr;
        struct {
            struct IAPPlatformPendingControl control;
            IAPBool                          result;
        } control_response;
    };
};

struct IAPContext {
    /* set by user */
    void*          platform; /* opaque to platform functions */
    struct IAPOpts opts;     /* options */

    /* iap_feed_hid_report */
    uint8_t* hid_recv_buf;
    size_t   hid_recv_buf_cursor;
    size_t   hid_recv_held; /* a request's size, held until the frame being sent is out, or 0 */
    /* _iap_send_packet, _iap_send_hid_reports */
    uint8_t* send_buf;
    size_t   send_buf_sending_cursor;
    size_t   send_buf_sending_range_begin;
    size_t   send_buf_sending_range_end;
    /* _iap_send_next_report */
    /* for library-oriented, manageable events */
    IAPOnSendComplete on_send_complete;
    /* for user-oriented, unexpectable events */
    struct IAPActiveEvent active_events[2];
    /* _iap_feed_packet */
    int32_t handling_trans_id;
    /* iap.c */
    /* Context and Audio buttons keep separate states */
    struct IAPRemoteButtons      remote_buttons[2];
    struct IAPPlatformArtwork    artwork;
    size_t                       artwork_cursor;
    uint16_t                     trans_id;
    uint16_t                     artwork_chunk_index;
    int32_t                      artwork_trans_id;
    uint16_t                     artwork_data_command;
    uint8_t                      artwork_data_lingo;
    uint32_t                     db_record_index;
    uint32_t                     db_record_end;
    int32_t                      db_record_trans_id;
    uint8_t                      db_record_type;
    uint8_t                      trans_id_support; /* TransIDSupport */
    uint8_t                      auth_major;       /* accessory's auth protocol */
    IAPBool                      auth_challenged;  /* its signature asked for */
    uint32_t                     lingoes;          /* IdentifyDeviceLingoes' bits, 0 by IDPS */
    uint32_t                     idps_lingoes;     /* IDPS IdentifyToken's, as those bits */
    uint32_t                     acc_info_caps;    /* RetAccessoryInfo's, those we ask */
    uint32_t                     acc_info_asked;   /* GetAccessoryInfo types sent */
    /* notification.c */
    /* DisplayRemote::SetRemoteEventNotification */
    uint32_t enabled_notifications_3;
    uint32_t notifications_3;
    /* ExtendedInterface::SetPlayStatusChangeNotification */
    uint32_t enabled_notifications_4;
    uint32_t notifications_4;
    /* notification data */
    struct _IAPNotifyState notification_data;
    uint8_t                notification_tick;
    /* _iap_send_hid_reports */
    uint8_t* hid_send_staging_buf;
    IAPBool  send_busy : 1;
    IAPBool  flushing_notifications : 1;
    IAPBool  waiting_for_audio_attrs_ack : 1;
    IAPBool  power_off_pending : 1; /* NotifyIPodStateChange to send */
    int32_t  audio_attrs_trans_id; /* the TrackNewAudioAttributes owed an ack */

    uint8_t phase; /* IAPPhase */
};

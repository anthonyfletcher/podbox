#include <inttypes.h>
#include <string.h>

#include "constants.h"
#include "endian.h"
#include "iap.h"
#include "macros.h"
#include "pack-util.h"
#include "platform.h"
#include "span.h"
#include "spec/iap.h"
#include "unaligned.h"

enum TransIDSupport {
    TransIDUnknown,
    TransIDSupported,
    TransIDNotSupported,
};

static struct IAPContextButtons parse_context_button_bits(uint8_t bits[4], struct IAPContextButtons* current) {
    struct IAPContextButtons new;
    struct IAPContextButtons released;

#define process(field, Mask, bits)                                    \
    new.field      = !!(bits & IAPContextButtonStatusButtons_##Mask); \
    released.field = current->field && !new.field;

    process(play_pause, PlayPause, bits[0]);
    process(volume_up, VolumeUp, bits[0]);
    process(volume_down, VolumeDown, bits[0]);
    process(next_track, NextTrack, bits[0]);
    process(prev_track, PrevTrack, bits[0]);
    process(next_album, NextAlbum, bits[0]);
    process(prev_album, PrevAlbum, bits[0]);
    process(stop, Stop, bits[0]);
    process(play, PlayResume, bits[1]);
    process(pause, Pause, bits[1]);
    process(mute_toggle, MuteToggle, bits[1]);
    process(next_chapter, NextChapter, bits[1]);
    process(prev_chapter, PrevChapter, bits[1]);
    process(next_playlist, NextPlaylist, bits[1]);
    process(prev_playlist, PrevPlaylist, bits[1]);
    process(shuffle_advance, ShuffleSettingAdvance, bits[1]);
    process(repeat_advance, RepeatSettingAdvance, bits[2]);

#undef process

    *current = new;
    return released;
}

/* A held Next or Previous turns into a scan after two seconds; the scan
 * bits scan at once. A button is let go 200ms after its last report, so a
 * lost release does not hold it. From Gerrit 7906, except that album and
 * playlist buttons still skip a track. */
static void handle_remote_buttons(struct IAPContext* ctx, uint8_t bits[4], unsigned int type) {
    struct IAPRemoteButtons* state = &ctx->remote_buttons[type];
    const uint32_t           now   = iap_platform_get_time_ms(ctx);
    const struct IAPPlatformPendingControl pending = {
        .req_command = IAPSimpleRemoteCommandID_ContextButtonStatus,
        .ack_command = (uint16_t)-1,
        .trans_id    = ctx->handling_trans_id,
        .lingo       = IAPLingoID_SimpleRemote,
    };
    const struct IAPContextButtons released = parse_context_button_bits(bits, &state->buttons);
    const uint8_t scan      = bits[2] & 0x30;
    const uint8_t skip      = bits[0] & 0x18;
    const int     direction = scan == 0x10 ? 1 : scan == 0x20 ? -1 :
                              scan ? 0 : skip == 0x08 ? 1 : skip == 0x10 ? -1 : 0;

    if(direction != state->direction) {
        /* a press shorter than the hold is a skip, sent at its release */
        if(state->seeking) {
            iap_platform_control(ctx, IAPPlatformControl_EndFFRew, pending);
        } else if(state->direction) {
            iap_platform_control(ctx, state->direction > 0 ? IAPPlatformControl_Next : IAPPlatformControl_Prev, pending);
        }
        state->seeking    = iap_false;
        state->direction  = direction;
        state->held_since = now;
    }
    if(direction && (scan != 0 || (uint32_t)(now - state->held_since) >= 2000) && !state->seeking) {
        iap_platform_control(ctx, direction > 0 ? IAPPlatformControl_StartFF : IAPPlatformControl_StartRew, pending);
        state->seeking = iap_true;
    }
    state->last_packet = now;
    state->active      = (bits[0] | bits[1] | bits[2] | bits[3]) != 0;

    const struct {
        IAPBool                 released;
        enum IAPPlatformControl control;
    } table[] = {
        {released.play_pause, IAPPlatformControl_TogglePlayPause},
        {released.volume_up, IAPPlatformControl_VolumeUp},
        {released.volume_down, IAPPlatformControl_VolumeDown},
        {released.next_album, IAPPlatformControl_Next},
        {released.prev_album, IAPPlatformControl_Prev},
        {released.stop, IAPPlatformControl_Stop},
        {released.play, IAPPlatformControl_Play},
        {released.pause, IAPPlatformControl_Pause},
        {released.mute_toggle, IAPPlatformControl_ToggleMute},
        {released.next_chapter, IAPPlatformControl_NextChapter},
        {released.prev_chapter, IAPPlatformControl_PrevChapter},
        {released.next_playlist, IAPPlatformControl_Next},
        {released.prev_playlist, IAPPlatformControl_Prev},
    };
    for(size_t i = 0; i < array_size(table); i += 1) {
        if(table[i].released) {
            iap_platform_control(ctx, table[i].control, pending);
        }
    }
    if(released.shuffle_advance) {
        uint8_t current;
        if(iap_platform_get_shuffle_setting(ctx, &current)) {
            iap_platform_set_shuffle_setting(ctx, (current + 1) % IAPIPodStateShuffleSettingState_Albums, iap_false);
        }
    }
    if(released.repeat_advance) {
        uint8_t current;
        if(iap_platform_get_repeat_setting(ctx, &current)) {
            /* Off, All, One, as the player's Settings order them */
            uint8_t next = IAPIPodStateRepeatSettingState_Off;
            if(current == IAPIPodStateRepeatSettingState_Off) {
                next = IAPIPodStateRepeatSettingState_All;
            } else if(current == IAPIPodStateRepeatSettingState_All) {
                next = IAPIPodStateRepeatSettingState_One;
            }
            iap_platform_set_repeat_setting(ctx, next, iap_false);
        }
    }
}

void iap_remote_buttons_tick(struct IAPContext* ctx) {
    const uint32_t now = iap_platform_get_time_ms(ctx);
    for(unsigned int i = 0; i < array_size(ctx->remote_buttons); i += 1) {
        struct IAPRemoteButtons* state = &ctx->remote_buttons[i];
        if(state->active && (uint32_t)(now - state->last_packet) >= 200) {
            uint8_t none[4] = {0};
            handle_remote_buttons(ctx, none, i);
        }
    }
}

IAPBool iap_init_ctx(struct IAPContext* ctx, struct IAPOpts opts, void* platform) {
    const uint16_t max_input_hid_desc_size = opts.usb_highspeed ? 0x02FF : 0x3F;

    memset(ctx, 0, sizeof(*ctx));
    ctx->opts     = opts;
    ctx->platform = platform;

    ctx->hid_recv_buf = iap_platform_malloc(ctx, HID_BUFFER_SIZE, 0);
    check_ret(ctx->hid_recv_buf != NULL, iap_false);
    ctx->send_buf = iap_platform_malloc(ctx, SEND_BUFFER_SIZE, 0);
    check_ret(ctx->send_buf != NULL, iap_false);
    ctx->handling_trans_id    = -1;
    ctx->trans_id_support     = TransIDUnknown;
    ctx->notification_data.chapter_index = 0xFFFFFFFF;
    ctx->hid_send_staging_buf = iap_platform_malloc(ctx, max_input_hid_desc_size + 1 /* report id */, IAPPlatformMallocFlags_Uncached);
    check_ret(ctx->hid_send_staging_buf != NULL, iap_false);
    ctx->phase = IAPPhase_Connected;
    return iap_true;
}

IAPBool iap_deinit_ctx(struct IAPContext* ctx) {
    if(ctx->artwork.valid) {
        iap_platform_close_artwork(ctx, &ctx->artwork);
    }
    iap_platform_free(ctx, ctx->hid_send_staging_buf);
    iap_platform_free(ctx, ctx->hid_recv_buf);
    iap_platform_free(ctx, ctx->send_buf);
    return iap_true;
}

#define read_request(Type)                                                      \
    const struct Type* request = iap_span_read(request_span, sizeof(*request)); \
    check_ret(request != NULL, -IAPAckStatus_EBadParameter);

#define alloc_response_extra(Type, extra)                                             \
    struct Type* response = iap_span_alloc(response_span, sizeof(*response) + extra); \
    check_ret(response != NULL, -IAPAckStatus_EOutOfResource);

#define alloc_response(Type) alloc_response_extra(Type, 0)

static uint32_t play_stage_change_notification_set_mask_to_type_mask(uint32_t mask) {
    uint32_t ret = 0;
    if(mask & IAPStatusChangeNotificationBits_Basic) {
        ret |= 1 << IAPStatusChangeNotificationType_PlaybackStopped |
               1 << IAPStatusChangeNotificationType_PlaybackFEWSeekStop |
               1 << IAPStatusChangeNotificationType_PlaybackREWSeekStop;
    }
    if(mask & IAPStatusChangeNotificationBits_Extended) {
        ret |= 1 << IAPStatusChangeNotificationType_PlaybackStatusExtended;
    }
    if(mask & IAPStatusChangeNotificationBits_TrackIndex) {
        ret |= 1 << IAPStatusChangeNotificationType_TrackIndex;
    }
    if(mask & IAPStatusChangeNotificationBits_TrackTimeOffsetMSec) {
        ret |= 1 << IAPStatusChangeNotificationType_TrackTimeOffsetMSec;
    }
    if(mask & IAPStatusChangeNotificationBits_TrackTimeOffsetSec) {
        ret |= 1 << IAPStatusChangeNotificationType_TrackTimeOffsetSec;
    }
    if(mask & IAPStatusChangeNotificationBits_ChapterIndex) {
        ret |= 1 << IAPStatusChangeNotificationType_ChapterIndex;
    }
    if(mask & IAPStatusChangeNotificationBits_TrackUniqueID) {
        ret |= 1 << IAPStatusChangeNotificationType_TrackUniqueID;
    }
    if(mask & IAPStatusChangeNotificationBits_TrackCapsChanged) {
        ret |= 1 << IAPStatusChangeNotificationType_TrackCapsChanged;
    }
    if(mask & IAPStatusChangeNotificationBits_PlaybackEngineContentsChanged) {
        ret |= 1 << IAPStatusChangeNotificationType_PlaybackEngineContentsChanged;
    }
    return ret;
}

static IAPBool send_artwork_chunk_cb(struct IAPContext* ctx);

static IAPBool send_artwork_chunk(struct IAPContext* ctx) {
    struct IAPSpan request = _iap_get_buffer_for_send_payload(ctx);
    if(ctx->artwork_chunk_index == 0) {
        struct IAPRetTrackArtworkDataFirstPayload* payload = iap_span_alloc(&request, sizeof(*payload));

        payload->index                = swap_16(ctx->artwork_chunk_index);
        payload->pixel_format         = ctx->artwork.color ? IAPArtworkPixelFormats_RGB565LE : IAPArtworkPixelFormats_Mono;
        payload->pixel_width          = swap_16(ctx->artwork.width);
        payload->pixel_height         = swap_16(ctx->artwork.height);
        payload->inset_top_left_x     = 0;
        payload->inset_top_left_y     = 0;
        payload->inset_bottom_right_x = payload->pixel_width;
        payload->inset_bottom_right_y = payload->pixel_height;
        payload->stride               = swap_32(ctx->artwork.width * 2); /* TODO: support stride */
    } else {
        struct IAPRetTrackArtworkDataSubsequenctPayload* payload = iap_span_alloc(&request, sizeof(*payload));

        payload->index = swap_16(ctx->artwork_chunk_index);
    }
    struct IAPSpan artwork = {0};
    size_t         copy_size = 0;
    IAPBool        more      = iap_true; /* a single-report first chunk holds none of the image */
    if(!ctx->opts.artwork_single_report || ctx->artwork_chunk_index != 0) {
        check_ret(iap_platform_get_artwork_ptr(ctx, &ctx->artwork, &artwork), iap_false);
        check_ret(iap_span_read(&artwork, ctx->artwork_cursor) != NULL, iap_false); /* skip already read chunk */
        copy_size = min((ctx->opts.artwork_single_report ? 48 : request.size), artwork.size);
        memcpy(iap_span_alloc(&request, copy_size), iap_span_read(&artwork, copy_size), copy_size);
        more = artwork.size > 0;
    }
    check_ret(_iap_send_packet(ctx, ctx->artwork_data_lingo, ctx->artwork_data_command, ctx->artwork_trans_id, request.ptr), iap_false);
    if(more) {
        /* more to send, ask to call again */
        ctx->artwork_cursor += copy_size;
        ctx->artwork_chunk_index += 1;
        ctx->on_send_complete = send_artwork_chunk_cb;
        print("track artwork left %zu bytes", artwork.size);
    } else {
        /* finished, free artwork */
        check_ret(iap_platform_close_artwork(ctx, &ctx->artwork), iap_false);
        ctx->artwork.valid = iap_false;
        print("track artwork done");
    }
    return iap_true;
}

/* A transfer that fails ends there, or every later request is refused */
static IAPBool send_artwork_chunk_cb(struct IAPContext* ctx) {
    if(send_artwork_chunk(ctx)) {
        return iap_true;
    }
    if(ctx->artwork.valid) {
        iap_platform_close_artwork(ctx, &ctx->artwork);
        ctx->artwork.valid = iap_false;
    }
    return iap_false;
}

static IAPBool send_db_record_cb(struct IAPContext* ctx);

/* A cover and a list of records are sent through the one on_send_complete,
 * so a request for either ends a transfer of both */
static void end_artwork_and_records(struct IAPContext* ctx) {
    if(ctx->on_send_complete == send_artwork_chunk_cb || ctx->on_send_complete == send_db_record_cb) {
        ctx->on_send_complete = NULL;
    }
    if(ctx->artwork.valid) {
        iap_platform_close_artwork(ctx, &ctx->artwork);
        ctx->artwork.valid = iap_false;
    }
}

/* The time is ignored, as a track has one image; a request for another
 * track's ends the transfer under way */
static int32_t start_artwork_data(struct IAPContext* ctx, struct IAPSpan* request_span, IAPBool ext) {
    read_request(IAPGetTrackArtworkDataPayload);
    check_ret(swap_16(request->format_id) == IAP_ARTWORK_FORMAT_ID, -IAPAckStatus_EBadParameter);
    end_artwork_and_records(ctx);

    check_ret(iap_platform_open_artwork(ctx, swap_32(request->track_index), &ctx->artwork), -IAPAckStatus_EBadParameter);
    ctx->artwork.valid       = iap_true;
    ctx->artwork_cursor      = 0;
    ctx->artwork_chunk_index = 0;
    ctx->artwork_trans_id    = ctx->handling_trans_id;
    if(ext) {
        ctx->artwork_data_lingo   = IAPLingoID_ExtendedInterface;
        ctx->artwork_data_command = IAPExtendedInterfaceCommandID_RetTrackArtworkData;
    } else {
        ctx->artwork_data_lingo   = IAPLingoID_DisplayRemote;
        ctx->artwork_data_command = IAPDisplayRemoteCommandID_RetTrackArtworkData;
    }
    check_ret(send_artwork_chunk_cb(ctx), -IAPAckStatus_ECommandFailed);
    return 0;
}

/* A track's one image is at its start; none, no times */
static int32_t put_artwork_times(struct IAPContext* ctx, struct IAPSpan* request_span, struct IAPSpan* response_span) {
    read_request(IAPGetTrackArtworkTimesPayload);
    if(request->artwork_index == 0 && request->artwork_count != 0 &&
       swap_16(request->format_id) == IAP_ARTWORK_FORMAT_ID &&
       iap_platform_track_has_art(ctx, swap_32(request->track_index))) {
        /* the response span is byte-aligned: a uint32_t store through it
         * data-aborts on ARM */
        check_ret(iap_span_write_32(response_span, 0), -IAPAckStatus_EOutOfResource);
    }
    return 0;
}

/* one ReturnCategorizedDatabaseRecords per record, the next sent once this one is out */
static IAPBool send_db_record_cb(struct IAPContext* ctx) {
    struct IAPSpan request = _iap_get_buffer_for_send_payload(ctx);

    struct IAPReturnCategorizedDatabaseRecordsPayload* payload = iap_span_alloc(&request, sizeof(*payload));
    check_ret(payload != NULL, iap_false);
    payload->index = swap_32(ctx->db_record_index);
    check_ret(iap_platform_get_db_record(ctx, ctx->db_record_type, ctx->db_record_index, &request), iap_false);
    check_ret(_iap_send_packet(ctx, IAPLingoID_ExtendedInterface, IAPExtendedInterfaceCommandID_ReturnCategorizedDatabaseRecords, ctx->db_record_trans_id, request.ptr), iap_false);
    ctx->db_record_index += 1;
    if(ctx->db_record_index < ctx->db_record_end) {
        ctx->on_send_complete = send_db_record_cb;
    }
    return iap_true;
}

static int32_t ipod_ack(uint16_t command, enum IAPAckStatus status, struct IAPSpan* response_span, uint16_t ret) {
    alloc_response(IAPIPodAckPayload);
    response->status = status;
    response->id     = command;
    return ret;
}

static int32_t ipod_ack_ext(uint16_t command, enum IAPAckStatus status, struct IAPSpan* response_span) {
    alloc_response(IAPExtendedIPodAckPayload);
    response->id     = swap_16(command);
    response->status = status;
    return IAPExtendedInterfaceCommandID_IPodAck;
}

/* A song list being made into the Queue is acked when it is done, or the
 * accessory asks about a Queue half made */
static int32_t select_db_record(struct IAPContext* ctx, uint16_t command, uint8_t type, uint32_t index, uint8_t sort, struct IAPSpan* response_span) {
    check_ret(iap_platform_select_db_record(ctx, type, index, sort), -IAPAckStatus_EBadParameter);
    const struct IAPPlatformPendingControl pending = {
        .req_command = command,
        .ack_command = IAPExtendedInterfaceCommandID_IPodAck,
        .trans_id    = ctx->handling_trans_id,
        .lingo       = IAPLingoID_ExtendedInterface,
    };
    if(iap_platform_hold_selection(ctx, pending)) {
        response_span->ptr = NULL;
        return 0;
    }
    return ipod_ack_ext(command, IAPAckStatus_Success, response_span);
}

static int32_t handle_command(struct IAPContext* ctx, uint8_t lingo, uint16_t command, struct IAPSpan* request_span, struct IAPSpan* response_span) {
    switch(lingo) {
    case IAPLingoID_General:
        switch(command) {
        case IAPGeneralCommandID_RequestExtendedInterfaceMode: {
            alloc_response(IAPReturnExtendedInterfaceModePayload);
            response->is_ext_mode = 1;
            return IAPGeneralCommandID_ReturnExtendedInterfaceMode;
        } break;
        case IAPGeneralCommandID_EnterExtendedInterfaceMode:
        case IAPGeneralCommandID_ExitExtendedInterfaceMode: {
            /* deprecated, but accessories such as Onkyo receivers retry them
             * until acked; extended mode is always on, so both succeed */
            return ipod_ack(command, IAPAckStatus_Success, response_span, IAPGeneralCommandID_IPodAck);
        } break;
        case IAPGeneralCommandID_RetAccessoryInfo: {
            /* the strings in it are for the log alone */
            iap_platform_on_acc_info(ctx, request_span);
            uint8_t type;
            check_ret(iap_span_read_8(request_span, &type), -IAPAckStatus_EBadParameter);
            if(type == IAPAccInfoType_AccInfoCaps) {
                uint32_t caps;
                check_ret(iap_span_read_32(request_span, &caps), -IAPAckStatus_EBadParameter);
                /* the items from name (1) to payload size (9), as the
                 * serial side asks */
                ctx->acc_info_caps = caps & 0x3FE;
            }
            const uint32_t left = ctx->acc_info_caps & ~ctx->acc_info_asked;
            if(left == 0) {
                response_span->ptr = NULL;
                return 0;
            }
            const uint8_t next = __builtin_ctz(left);
            ctx->acc_info_asked |= 1 << next;
            check_ret(iap_span_write_8(response_span, next), -IAPAckStatus_EOutOfResource);
            if(next == IAPAccInfoType_MinDeviceFirmwareVersion) {
                /* the model, then the version ReturnIPodSoftwareVersion
                 * reports */
                uint8_t        buf[64];
                struct IAPSpan model = {buf, sizeof(buf)};
                check_ret(iap_platform_get_ipod_model_num(ctx, &model), -IAPAckStatus_ECommandFailed);
                check_ret(iap_span_append(response_span, buf, 4), -IAPAckStatus_EOutOfResource);
                check_ret(iap_span_write_8(response_span, 18), -IAPAckStatus_EOutOfResource);
                check_ret(iap_span_write_8(response_span, 7), -IAPAckStatus_EOutOfResource);
                check_ret(iap_span_write_8(response_span, 2), -IAPAckStatus_EOutOfResource);
            } else if(next == IAPAccInfoType_MinLingoVersion) {
                check_ret(iap_span_write_8(response_span, IAPLingoID_General), -IAPAckStatus_EOutOfResource);
            }
            return IAPGeneralCommandID_GetAccessoryInfo;
        } break;
        case IAPGeneralCommandID_RequestIPodName: {
            check_ret(
                iap_platform_get_ipod_name(ctx, response_span),
                -IAPAckStatus_EOutOfResource
            );

            return IAPGeneralCommandID_ReturnIPodName;
        } break;
        case IAPGeneralCommandID_RequestIPodSoftwareVersion: {
            alloc_response(IAPReturnIPodSoftwareVersionPayload);
            response->major    = 18;
            response->minor    = 7;
            response->revision = 2;
            return IAPGeneralCommandID_ReturnIPodSoftwareVersion;
        } break;
        case IAPGeneralCommandID_RequestIPodSerialNum: {
            check_ret(iap_platform_get_ipod_serial_num(ctx, response_span), -IAPAckStatus_ECommandFailed);
            return IAPGeneralCommandID_ReturnIPodSerialNum;
        } break;
        case IAPGeneralCommandID_RequestIPodModelNum: {
            check_ret(iap_platform_get_ipod_model_num(ctx, response_span), -IAPAckStatus_EOutOfResource);
            return IAPGeneralCommandID_ReturnIPodModelNum;
        } break;
        case IAPGeneralCommandID_RequestTransportMaxPayloadSize: {
            alloc_response(IAPReturnTransportMaxPayloadSizePayload);
            response->max_payload_size = swap_16(HID_BUFFER_SIZE - 1 /*sync*/ - 1 /*sof*/ - 3 /*length*/ - 1 /*checksum*/);
            return IAPGeneralCommandID_ReturnTransportMaxPayloadSize;
        } break;
        case IAPGeneralCommandID_RequestLingoProtocolVersion: {
            static const struct {
                uint8_t major;
                uint8_t minor;
            } table[] = {
                [IAPLingoID_General]            = {1, 9},
                [IAPLingoID_Microphone]         = {1, 1},
                [IAPLingoID_SimpleRemote]       = {1, 4},
                [IAPLingoID_DisplayRemote]      = {1, 5},
                [IAPLingoID_ExtendedInterface]  = {1, 14},
                [IAPLingoID_AccessoryPower]     = {1, 1},
                [IAPLingoID_USBHostMode]        = {1, 0},
                [IAPLingoID_RFTuner]            = {1, 1},
                [IAPLingoID_AccessoryEqualizer] = {1, 0},
                [IAPLingoID_Sports]             = {1, 1},
                [IAPLingoID_DigitalAudio]       = {1, 3},
                [IAPLingoID_Storage]            = {1, 2},
                [IAPLingoID_IPodOut]            = {1, 0},
                [IAPLingoID_Location]           = {1, 0},
            };

            read_request(IAPRequestLingoProtocolVersionPayload);
            check_ret(request->lingo < array_size(table), -IAPAckStatus_EBadParameter);

            alloc_response(IAPReturnLingoProtocolVersionPayload);
            response->lingo = request->lingo;
            response->major = table[request->lingo].major;
            response->minor = table[request->lingo].minor;
            return IAPGeneralCommandID_ReturnLingoProtocolVersion;
        } break;
        case IAPGeneralCommandID_GetIPodOptions: {
            alloc_response(IAPRetIPodOptionsPayload);
            response->state = 0;
            return IAPGeneralCommandID_RetIPodOptions;
        } break;
        case IAPGeneralCommandID_GetIPodPreferences: {
            read_request(IAPGetIPodPreferencesPayload);
            alloc_response(IAPRetIPodPreferencesPayload);
            response->class_id   = request->class_id;
            response->setting_id = 0; /* TODO: return actual value */
            if(request->class_id == IAPIPodPereferenceClassID_LineOutUsage) {
                IAPBool used;
                check_ret(iap_platform_get_lineout_usage(ctx, &used), -IAPAckStatus_ECommandFailed);
                response->setting_id = used ? IAPIPodPreferenceLineOutUsageSettingID_Used
                                            : IAPIPodPreferenceLineOutUsageSettingID_NotUsed;
            }
            return IAPGeneralCommandID_RetIPodPreferences;
        } break;
        case IAPGeneralCommandID_SetIPodPreferences: {
            read_request(IAPSetIPodPreferencesPayload);
            /* TODO: handle preferences */
            return ipod_ack(command, IAPAckStatus_Success, response_span, IAPGeneralCommandID_IPodAck);
        } break;
        case IAPGeneralCommandID_SetUIMode: {
            read_request(IAPSetUIModePayload);
            return ipod_ack(command, IAPAckStatus_Success, response_span, IAPGeneralCommandID_IPodAck);
        } break;
        case IAPGeneralCommandID_GetIPodOptionsForLingo: {
            read_request(IAPGetIPodOptionsForLingoPayload);
            alloc_response(IAPRetIPodOptionsForLingoPayload);
            response->lingo_id = request->lingo_id;
            switch(request->lingo_id) {
            case IAPLingoID_General:
                response->bits = swap_64(IAPRetIPodOptionsForLingoGeneralBits_LineOutUsage);
                break;
            case IAPLingoID_SimpleRemote:
                response->bits = swap_64(IAPRetIPodOptionsForLingoSimpleRemoteBits_ContextSpecificControls |
                                         IAPRetIPodOptionsForLingoSimpleRemoteBits_AudioMediaControls);
                break;
            case IAPLingoID_DisplayRemote: /* bit 0 as the serial side's */
                response->bits = swap_64(1 << 0);
                break;
            case IAPLingoID_ExtendedInterface:
                response->bits = swap_64(IAPRetIPodOptionsForLingoExtendedInterfaceBits_PlayControl);
                break;
            case IAPLingoID_DigitalAudio:
            case IAPLingoID_Storage: /* caps and free space; no iTunes Tagging */
                response->bits = 0;
                break;
            default: /* not supported */
                return -IAPAckStatus_EBadParameter;
            }
            return IAPGeneralCommandID_RetIPodOptionsForLingo;
        } break;
        case IAPGeneralCommandID_GetSupportedEventNotification: {
            /* refused, as the serial side refuses it */
            return -IAPAckStatus_EBadParameter;
        } break;
        case IAPGeneralCommandID_SetAvailableCurrent: {
            read_request(IAPSetAvailableCurrentPayload);
            return ipod_ack(command, IAPAckStatus_Success, response_span, IAPGeneralCommandID_IPodAck);
        } break;
        case IAPGeneralCommandID_SetEventNotification: {
            read_request(IAPSetEventNotificationPayload);
            return ipod_ack(command, IAPAckStatus_Success, response_span, IAPGeneralCommandID_IPodAck);
        } break;
        }
        break;
    case IAPLingoID_SimpleRemote:
        switch(command) {
        case IAPSimpleRemoteCommandID_ContextButtonStatus:
        case IAPSimpleRemoteCommandID_AudioButtonStatus: {
            check_ret(request_span->size >= 1 && request_span->size <= 4, -IAPAckStatus_EBadParameter);
            uint8_t bits[4] = {0};
            for(int i = 0; i < 4 && request_span->size > 0; i += 1) {
                iap_span_read_8(request_span, &bits[i]);
            }
            if(command == IAPSimpleRemoteCommandID_AudioButtonStatus) {
                /* Audio's scan bits are 1 and 2 where Context's are 4 and 5,
                 * and its last byte is reserved */
                bits[2] = (bits[2] & 1) | ((bits[2] & 6) << 3);
                bits[3] = 0;
                handle_remote_buttons(ctx, bits, 1);
                return ipod_ack(command, IAPAckStatus_Success, response_span, IAPSimpleRemoteCommandID_IPodAck);
            }
            handle_remote_buttons(ctx, bits, 0);
            response_span->ptr = NULL;
            return 0;
        } break;
        }
        break;
    case IAPLingoID_DisplayRemote:
        switch(command) {
        case IAPDisplayRemoteCommandID_SetCurrentEQProfileIndex: {
            read_request(IAPSetCurrentEQProfileIndexPayload);
            return ipod_ack(command, IAPAckStatus_Success, response_span, IAPDisplayRemoteCommandID_IPodAck);
        } break;
        case IAPDisplayRemoteCommandID_SetRemoteEventNotification: {
            read_request(IAPSetRemoteEventNotificationPayload);
            ctx->notifications_3         = 0;
            ctx->enabled_notifications_3 = swap_32(request->mask);
            return ipod_ack(command, IAPAckStatus_Success, response_span, IAPDisplayRemoteCommandID_IPodAck);
        } break;
        case IAPDisplayRemoteCommandID_GetIPodStateInfo: {
            read_request(IAPGetIPodStateInfoPayload);
            check_ret(response_span->size >= sizeof(struct IAPIPodStatePayload), -IAPAckStatus_EOutOfResource);
            ((struct IAPIPodStatePayload*)response_span->ptr)->type = request->type;
            switch(request->type) {
            case IAPIPodStateType_TrackTimePositionMSec: {
                struct IAPPlatformPlayStatus status;
                check_ret(iap_platform_get_play_status(ctx, &status), -IAPAckStatus_ECommandFailed);
                alloc_response(IAPIPodStateTrackTimePositionMSecPayload);
                response->position_ms = swap_32(status.track_pos_ms);
                return IAPDisplayRemoteCommandID_RetIPodStateInfo;
            } break;
            case IAPIPodStateType_TrackPlaybackIndex: {
                struct IAPPlatformPlayStatus status;
                check_ret(iap_platform_get_play_status(ctx, &status), -IAPAckStatus_ECommandFailed);
                alloc_response(IAPIPodStateTrackPlaybackIndexPayload);
                response->index = swap_32(status.track_index);
                return IAPDisplayRemoteCommandID_RetIPodStateInfo;
            } break;
            case IAPIPodStateType_ChapterIndex: {
                struct IAPPlatformPlayStatus status;
                check_ret(iap_platform_get_play_status(ctx, &status), -IAPAckStatus_ECommandFailed);
                struct IAPPlatformChapter chapter = {0};
                const IAPBool             has     = iap_platform_get_chapter(ctx, 0xFFFFFFFF, &chapter);
                alloc_response(IAPIPodStateChapterIndexPayload);
                response->index         = swap_32(status.track_index);
                response->chapter_count = swap_16(has ? chapter.count : 0);
                response->chapter_index = swap_16(has ? chapter.index : 0xFFFF);
                return IAPDisplayRemoteCommandID_RetIPodStateInfo;
            } break;
            case IAPIPodStateType_PlayStatus: {
                struct IAPPlatformPlayStatus status;
                check_ret(iap_platform_get_play_status(ctx, &status), -IAPAckStatus_ECommandFailed);
                alloc_response(IAPIPodStatePlayStatusPayload);
                response->status = status.state; /* TODO: convert enum */
                return IAPDisplayRemoteCommandID_RetIPodStateInfo;
            } break;
            case IAPIPodStateType_Volume: {
                struct IAPPlatformVolumeStatus status;
                check_ret(iap_platform_get_volume(ctx, &status), -IAPAckStatus_ECommandFailed);
                alloc_response(IAPIPodStateVolumePayload);
                response->mute_state = status.muted;
                response->ui_volume  = status.volume;
                return IAPDisplayRemoteCommandID_RetIPodStateInfo;
            } break;
            case IAPIPodStateType_Power: {
                struct IAPPlatformPowerStatus status;
                check_ret(iap_platform_get_power_status(ctx, &status), -IAPAckStatus_ECommandFailed);
                alloc_response(IAPIPodStatePowerPayload);
                response->power_state   = status.state; /* TODO: convert enum */
                response->battery_level = status.battery_level;
                return IAPDisplayRemoteCommandID_RetIPodStateInfo;
            } break;
            case IAPIPodStateType_EQSetting: {
                alloc_response(IAPIPodStateEQSettingPayload);
                /* no eq setting support yet */
                response->eq_index = 0;
                return IAPDisplayRemoteCommandID_RetIPodStateInfo;
            } break;
            case IAPIPodStateType_ShuffleSetting: {
                alloc_response(IAPIPodStateShuffleSettingPayload);
                check_ret(iap_platform_get_shuffle_setting(ctx, &response->shuffle_state), -IAPAckStatus_ECommandFailed);
                return IAPDisplayRemoteCommandID_RetIPodStateInfo;
            } break;
            case IAPIPodStateType_RepeatSetting: {
                alloc_response(IAPIPodStateRepeatSettingPayload);
                check_ret(iap_platform_get_repeat_setting(ctx, &response->repeat_state), -IAPAckStatus_ECommandFailed);
                return IAPDisplayRemoteCommandID_RetIPodStateInfo;
            } break;
            case IAPIPodStateType_DateTimeSetting: {
                struct IAPDateTime time;
                check_ret(iap_platform_get_date_time(ctx, &time), -IAPAckStatus_ECommandFailed);
                alloc_response(IAPIPodStateDateTimeSettingPayload);
                response->year   = swap_16(time.year);
                response->month  = time.month;
                response->day    = time.day;
                response->hour   = time.hour;
                response->minute = time.minute;
                return IAPDisplayRemoteCommandID_RetIPodStateInfo;
            } break;
            case IAPIPodStateType_AlarmSetting: {
                alloc_response(IAPIPodStateAlarmSettingPayload);
                return IAPDisplayRemoteCommandID_RetIPodStateInfo;
            } break;
            case IAPIPodStateType_BacklightLevel: {
                alloc_response(IAPIPodStateBacklightLevelPayload);
                check_ret(iap_platform_get_backlight_level(ctx, &response->level), -IAPAckStatus_ECommandFailed);
                return IAPDisplayRemoteCommandID_RetIPodStateInfo;
            } break;
            case IAPIPodStateType_HoldSwitchState: {
                IAPBool state;
                check_ret(iap_platform_get_hold_switch_state(ctx, &state), -IAPAckStatus_ECommandFailed);
                alloc_response(IAPIPodStateHoldSwitchStatePayload);
                response->state = state;
                return IAPDisplayRemoteCommandID_RetIPodStateInfo;
            } break;
            case IAPIPodStateType_SoundCheckState: {
                alloc_response(IAPIPodStateSoundCheckStatePayload);
                response->state = 0; /* no sound check */
                return IAPDisplayRemoteCommandID_RetIPodStateInfo;
            } break;
            case IAPIPodStateType_AudiobookSpeeed: {
                alloc_response(IAPIPodStateAudiobookSpeeedPayload);
                response->speed = iap_platform_get_audiobook_speed(ctx);
                return IAPDisplayRemoteCommandID_RetIPodStateInfo;
            } break;
            case IAPIPodStateType_TrackTimePositionSec: {
                struct IAPPlatformPlayStatus status;
                check_ret(iap_platform_get_play_status(ctx, &status), -IAPAckStatus_ECommandFailed);
                alloc_response(IAPIPodStateTrackTimePositionSecPayload);
                response->position_s = swap_16(status.track_pos_ms / 1000);
                return IAPDisplayRemoteCommandID_RetIPodStateInfo;
            } break;
            case IAPIPodStateType_AbsoluteVolume: {
                struct IAPPlatformVolumeStatus status;
                check_ret(iap_platform_get_volume(ctx, &status), -IAPAckStatus_ECommandFailed);
                alloc_response(IAPIPodStateAbsoluteVolumePayload);
                response->mute_state      = status.muted;
                response->ui_volume       = status.volume;
                response->absolute_volume = status.volume;
                return IAPDisplayRemoteCommandID_RetIPodStateInfo;
            } break;
            case IAPIPodStateType_TrackCaps: {
                struct IAPPlatformPlayStatus status;
                check_ret(iap_platform_get_play_status(ctx, &status), -IAPAckStatus_ECommandFailed);
                alloc_response(IAPIPodStateTrackCapsPayload);
                response->caps = swap_32(status.track_caps);
                return IAPDisplayRemoteCommandID_RetIPodStateInfo;
            } break;
            case IAPIPodStateType_PlaybackEngineContents: {
                alloc_response(IAPIPodStatePlaybackEngineContentsPayload);
                response->count = 0; /* TODO: shoud be supported? */
                return IAPDisplayRemoteCommandID_RetIPodStateInfo;
            } break;
            default:
                warn("invalid request type 0x%02" PRIX8, request->type);
                return -IAPAckStatus_EBadParameter;
            }
        } break;
        case IAPDisplayRemoteCommandID_SetIPodStateInfo: {
            check_ret(request_span->size >= 1, -IAPAckStatus_EBadParameter);
            switch(request_span->ptr[0]) {
            case IAPIPodStateType_TrackTimePositionMSec: {
                read_request(IAPIPodStateTrackTimePositionMSecPayload);
                check_ret(iap_platform_set_position(ctx, swap_32(request->position_ms)), -IAPAckStatus_ECommandFailed);
                return ipod_ack(command, IAPAckStatus_Success, response_span, IAPDisplayRemoteCommandID_IPodAck);
            } break;
            case IAPIPodStateType_TrackTimePositionSec: {
                read_request(IAPIPodStateTrackTimePositionSecPayload);
                check_ret(iap_platform_set_position(ctx, 1000 * (uint32_t)swap_16(request->position_s)), -IAPAckStatus_ECommandFailed);
                return ipod_ack(command, IAPAckStatus_Success, response_span, IAPDisplayRemoteCommandID_IPodAck);
            } break;
            case IAPIPodStateType_TrackPlaybackIndex: {
                read_request(IAPIPodStateTrackPlaybackIndexPayload);
                check_ret(iap_platform_set_playing_track(ctx, swap_32(request->index)), -IAPAckStatus_EBadParameter);
                return ipod_ack(command, IAPAckStatus_Success, response_span, IAPDisplayRemoteCommandID_IPodAck);
            } break;
            case IAPIPodStateType_ChapterIndex: {
                /* the chapter alone: the track is the playing one */
                check_ret(request_span->size >= 3, -IAPAckStatus_EBadParameter);
                const uint16_t index = (uint16_t)request_span->ptr[1] << 8 | request_span->ptr[2];
                check_ret(iap_platform_set_chapter(ctx, index), -IAPAckStatus_ECommandFailed);
                return ipod_ack(command, IAPAckStatus_Success, response_span, IAPDisplayRemoteCommandID_IPodAck);
            } break;
            case IAPIPodStateType_Volume: {
                read_request(IAPIPodStateVolumePayload);
                iap_platform_set_volume(ctx, request->ui_volume, request->mute_state != 0);
                return ipod_ack(command, IAPAckStatus_Success, response_span, IAPDisplayRemoteCommandID_IPodAck);
            } break;
            case IAPIPodStateType_AbsoluteVolume: {
                /* a UI volume of 0 defers to the absolute one */
                read_request(IAPIPodStateAbsoluteVolumePayload);
                iap_platform_set_volume(ctx, request->ui_volume ? request->ui_volume : request->absolute_volume, request->mute_state != 0);
                return ipod_ack(command, IAPAckStatus_Success, response_span, IAPDisplayRemoteCommandID_IPodAck);
            } break;
            case IAPIPodStateType_EQSetting: {
                /* the one profile */
                read_request(IAPIPodStateEQSettingPayload);
                return ipod_ack(command, request->eq_index == 0 ? IAPAckStatus_Success : IAPAckStatus_EBadParameter, response_span, IAPDisplayRemoteCommandID_IPodAck);
            } break;
            case IAPIPodStateType_ShuffleSetting: {
                /* tracks for albums too: the player has no album shuffle */
                read_request(IAPIPodStateShuffleSettingPayload);
                check_ret(request->shuffle_state <= IAPIPodStateShuffleSettingState_Albums, -IAPAckStatus_EBadParameter);
                check_ret(iap_platform_set_shuffle_setting(ctx, request->shuffle_state ? IAPIPodStateShuffleSettingState_Tracks : IAPIPodStateShuffleSettingState_Off, iap_false), -IAPAckStatus_ECommandFailed);
                return ipod_ack(command, IAPAckStatus_Success, response_span, IAPDisplayRemoteCommandID_IPodAck);
            } break;
            case IAPIPodStateType_RepeatSetting: {
                read_request(IAPIPodStateRepeatSettingPayload);
                check_ret(request->repeat_state <= IAPIPodStateRepeatSettingState_All, -IAPAckStatus_EBadParameter);
                check_ret(iap_platform_set_repeat_setting(ctx, request->repeat_state, iap_false), -IAPAckStatus_ECommandFailed);
                return ipod_ack(command, IAPAckStatus_Success, response_span, IAPDisplayRemoteCommandID_IPodAck);
            } break;
            case IAPIPodStateType_DateTimeSetting:
            case IAPIPodStateType_AlarmSetting:
            case IAPIPodStateType_BacklightLevel:
            case IAPIPodStateType_SoundCheckState:
            case IAPIPodStateType_AudiobookSpeeed:
                /* the player's own to set */
                return -IAPAckStatus_ECommandFailed;
            case IAPIPodStateType_PlayStatus:
                break;
            default:
                return -IAPAckStatus_EBadParameter;
            }
            /* some head units send Playing every few seconds while playing
             * and hold their audio until it is acked */
            read_request(IAPIPodStatePlayStatusPayload);
            int control;
            switch(request->status) {
            case IAPIPodStatePlayStatus_PlaybackStopped:
                control = IAPPlatformControl_Stop;
                break;
            case IAPIPodStatePlayStatus_Playing:
                control = IAPPlatformControl_Play;
                break;
            case IAPIPodStatePlayStatus_PlaybackPaused:
                control = IAPPlatformControl_Pause;
                break;
            case IAPIPodStatePlayStatus_FastForward:
                control = IAPPlatformControl_StartFF;
                break;
            case IAPIPodStatePlayStatus_FastRewind:
                control = IAPPlatformControl_StartRew;
                break;
            case IAPIPodStatePlayStatus_EndFastForwardRewind:
                control = IAPPlatformControl_EndFFRew;
                break;
            default:
                return -IAPAckStatus_ECommandFailed;
            }
            const struct IAPPlatformPendingControl pending = {
                .req_command = command,
                .ack_command = IAPDisplayRemoteCommandID_IPodAck,
                .trans_id    = ctx->handling_trans_id,
                .lingo       = lingo,
            };
            iap_platform_control(ctx, control, pending);
            response_span->ptr = NULL;
            return 0;
        } break;
        case IAPDisplayRemoteCommandID_GetPlayStatus: {
            struct IAPPlatformPlayStatus status;
            check_ret(iap_platform_get_play_status(ctx, &status), -IAPAckStatus_ECommandFailed);
            alloc_response(IAPRetPlayStatusPayload);
            response->state          = status.state; /* TODO: convert enum */
            response->track_index    = swap_32(status.track_index);
            response->track_pos_ms   = swap_32(status.track_pos_ms);
            response->track_total_ms = swap_32(status.track_total_ms);
            return IAPDisplayRemoteCommandID_RetPlayStatus;
        } break;
        case IAPDisplayRemoteCommandID_GetIndexedPlayingTrackInfo: {
            read_request(IAPGetIndexedPlayingTrackInfoPayload);
            check_ret(swap_32(request->track_index) < iap_platform_get_track_count(ctx), -IAPAckStatus_EBadParameter);
            check_ret(response_span->size > sizeof(struct IAPRetIndexedPlayingTrackInfoPayload), -IAPAckStatus_EBadParameter);
            ((struct IAPRetIndexedPlayingTrackInfoPayload*)response_span->ptr)->type = request->type;
            switch(request->type) {
            case IAPIndexedPlayingTrackInfoType_TrackCapsInfo: {
                uint32_t                    length;
                uint32_t                    caps;
                uint16_t                    chapters;
                struct IAPPlatformTrackInfo info = {.total_ms = &length, .caps = &caps, .chapter_count = &chapters};
                check_ret(iap_platform_get_indexed_track_info(ctx, swap_32(request->track_index), &info), -IAPAckStatus_EBadParameter);
                alloc_response(IAPRetIndexedPlayingTrackInfoTrackCapsInfoPayload);
                response->track_caps     = swap_32(caps);
                response->track_total_ms = swap_32(length);
                response->chapter_count  = swap_16(chapters);
                return IAPDisplayRemoteCommandID_RetIndexedPlayingTrackInfo;
            } break;
            case IAPIndexedPlayingTrackInfoType_ChapterTimeName: {
                /* a chapter not known goes as 0 and no name */
                alloc_response(IAPRetIndexedPlayingTrackInfoChapterTimeNamePayload);
                struct IAPPlatformChapter chapter = {.name = response_span};
                const IAPBool             has     = iap_platform_get_track_chapter(ctx, swap_32(request->track_index), swap_16(request->chapter_index), &chapter);
                response->offset_ms               = swap_32(has ? chapter.offset_ms : 0);
                if(!has) {
                    check_ret(iap_span_append(response_span, "", 1), -IAPAckStatus_EOutOfResource);
                }
                return IAPDisplayRemoteCommandID_RetIndexedPlayingTrackInfo;
            } break;
            case IAPIndexedPlayingTrackInfoType_ArtistName: {
                alloc_response(IAPRetIndexedPlayingTrackInfoArtistNamePayload);
                struct IAPPlatformTrackInfo info = {.artist = response_span};
                check_ret(iap_platform_get_indexed_track_info(ctx, swap_32(request->track_index), &info), -IAPAckStatus_EBadParameter);
                return IAPDisplayRemoteCommandID_RetIndexedPlayingTrackInfo;
            } break;
            case IAPIndexedPlayingTrackInfoType_AlbumName: {
                alloc_response(IAPRetIndexedPlayingTrackInfoAlbumNamePayload);
                struct IAPPlatformTrackInfo info = {.album = response_span};
                check_ret(iap_platform_get_indexed_track_info(ctx, swap_32(request->track_index), &info), -IAPAckStatus_EBadParameter);
                return IAPDisplayRemoteCommandID_RetIndexedPlayingTrackInfo;
            } break;
            case IAPIndexedPlayingTrackInfoType_GenreName: {
                alloc_response(IAPRetIndexedPlayingTrackInfoGenreNamePayload);
                struct IAPPlatformTrackInfo info = {.genre = response_span};
                check_ret(iap_platform_get_indexed_track_info(ctx, swap_32(request->track_index), &info), -IAPAckStatus_EBadParameter);
                return IAPDisplayRemoteCommandID_RetIndexedPlayingTrackInfo;
            } break;
            case IAPIndexedPlayingTrackInfoType_TrackTitle: {
                alloc_response(IAPRetIndexedPlayingTrackInfoTrackTitlePayload);
                struct IAPPlatformTrackInfo info = {.title = response_span};
                check_ret(iap_platform_get_indexed_track_info(ctx, swap_32(request->track_index), &info), -IAPAckStatus_EBadParameter);
                return IAPDisplayRemoteCommandID_RetIndexedPlayingTrackInfo;
            } break;
            case IAPIndexedPlayingTrackInfoType_ComposerName: {
                alloc_response(IAPRetIndexedPlayingTrackInfoComposerNamePayload);
                struct IAPPlatformTrackInfo info = {.composer = response_span};
                check_ret(iap_platform_get_indexed_track_info(ctx, swap_32(request->track_index), &info), -IAPAckStatus_EBadParameter);
                return IAPDisplayRemoteCommandID_RetIndexedPlayingTrackInfo;
            } break;
            case IAPIndexedPlayingTrackInfoType_Lyrics: {
                alloc_response_extra(IAPRetIndexedPlayingTrackInfoLyricsPayload, 1);
                response->info_bits = 0;
                response->index     = 0;
                response->lyrics[0] = '\0';
                return IAPDisplayRemoteCommandID_RetIndexedPlayingTrackInfo;
            } break;
            case IAPIndexedPlayingTrackInfoType_ArtworkCount: {
                /* no counts at all for a track without art */
                const IAPBool art = iap_platform_track_has_art(ctx, swap_32(request->track_index));
                alloc_response_extra(IAPRetIndexedPlayingTrackInfoArtworkCountPayload, art ? sizeof(struct IAPArtworkCount) : 0);
                if(art) {
                    response->data[0].format = swap_16(IAP_ARTWORK_FORMAT_ID);
                    response->data[0].count  = swap_16(1);
                }
                return IAPDisplayRemoteCommandID_RetIndexedPlayingTrackInfo;
            } break;
            default:
                return -IAPAckStatus_EBadParameter;
            }
        } break;
        case IAPDisplayRemoteCommandID_GetArtworkFormats: {
            alloc_response(IAPArtworkFormat);
            response->format_id    = swap_16(IAP_ARTWORK_FORMAT_ID);
            response->pixel_format = IAP_COLOR_ARTWORK ? IAPArtworkPixelFormats_RGB565LE : IAPArtworkPixelFormats_Mono;
            response->image_width  = swap_16(IAP_ARTWORK_WIDTH);
            response->image_height = swap_16(IAP_ARTWORK_HEIGHT);
            return IAPDisplayRemoteCommandID_RetArtworkFormats;
        } break;
        case IAPDisplayRemoteCommandID_GetNumPlayingTracks: {
            struct IAPPlatformPlayStatus status;
            check_ret(iap_platform_get_play_status(ctx, &status), -IAPAckStatus_ECommandFailed);
            alloc_response(IAPRetNumPlayingTracksPayload);
            response->num_playing_tracks = swap_32(status.track_count);
            return IAPDisplayRemoteCommandID_RetNumPlayingTracks;
        } break;
        case IAPDisplayRemoteCommandID_GetTrackArtworkData: {
            const int32_t ret = start_artwork_data(ctx, request_span, iap_false);
            check_ret(ret == 0, ret);
            /* responded in send_artwork_chunk_cb, no need to do it here */
            response_span->ptr = NULL;
            return 0;
        } break;
        case IAPDisplayRemoteCommandID_GetPowerBatteryState: {
            struct IAPPlatformPowerStatus status;
            check_ret(iap_platform_get_power_status(ctx, &status), -IAPAckStatus_ECommandFailed);
            alloc_response(IAPRetPowerBatteryStatePayload);
            response->power_state   = status.state; /* TODO: convert enum */
            response->battery_level = status.battery_level;
            return IAPDisplayRemoteCommandID_RetPowerBatteryState;
        } break;
        case IAPDisplayRemoteCommandID_GetTrackArtworkTimes: {
            const int32_t ret = put_artwork_times(ctx, request_span, response_span);
            check_ret(ret == 0, ret);
            return IAPDisplayRemoteCommandID_RetTrackArtworkTimes;
        } break;
        }
        break;
    case IAPLingoID_ExtendedInterface:
        switch(command) {
        case IAPExtendedInterfaceCommandID_GetCurrentPlayingTrackChapterInfo: {
            struct IAPPlatformChapter chapter = {0};
            const IAPBool             has     = iap_platform_get_chapter(ctx, 0xFFFFFFFF, &chapter);
            alloc_response(IAPReturnCurrentPlayingTrackChapterInfoPayload);
            response->count = swap_32(has ? chapter.count : 0);
            response->index = swap_32(has ? chapter.index : 0xFFFFFFFF);
            return IAPExtendedInterfaceCommandID_ReturnCurrentPlayingTrackChapterInfo;
        } break;
        case IAPExtendedInterfaceCommandID_SetCurrentPlayingTrackChapter: {
            read_request(IAPSetCurrentPlayingTrackChapterPayload);
            struct IAPPlatformPlayStatus status;
            check_ret(iap_platform_get_play_status(ctx, &status), -IAPAckStatus_ECommandFailed);
            check_ret(status.state != IAPIPodStatePlayStatus_PlaybackStopped, -IAPAckStatus_ECommandFailed);
            check_ret(iap_platform_set_chapter(ctx, swap_32(request->index)), -IAPAckStatus_EBadParameter);
            return ipod_ack_ext(command, IAPAckStatus_Success, response_span);
        } break;
        case IAPExtendedInterfaceCommandID_GetCurrentPlayingTrackChapterPlayStatus: {
            read_request(IAPGetCurrentPlayingTrackChapterPlayStatusPayload);
            struct IAPPlatformChapter chapter = {0};
            check_ret(iap_platform_get_chapter(ctx, swap_32(request->index), &chapter), -IAPAckStatus_EBadParameter);
            alloc_response(IAPReturnCurrentPlayingTrackChapterPlayStatusPayload);
            response->length_ms  = swap_32(chapter.length_ms);
            response->elapsed_ms = swap_32(chapter.elapsed_ms);
            return IAPExtendedInterfaceCommandID_ReturnCurrentPlayingTrackChapterPlayStatus;
        } break;
        case IAPExtendedInterfaceCommandID_GetCurrentPlayingTrackChapterName: {
            read_request(IAPGetCurrentPlayingTrackChapterNamePayload);
            struct IAPPlatformChapter chapter = {.name = response_span};
            check_ret(iap_platform_get_chapter(ctx, swap_32(request->index), &chapter), -IAPAckStatus_EBadParameter);
            return IAPExtendedInterfaceCommandID_ReturnCurrentPlayingTrackChapterName;
        } break;
        case IAPExtendedInterfaceCommandID_SetAudiobookSpeed: {
            /* normal speed only: the player has no other */
            check_ret(request_span->size >= 1, -IAPAckStatus_EBadParameter);
            return ipod_ack_ext(command, request_span->ptr[0] == IAPIPodStateAudiobookSpeeed_Normal ? IAPAckStatus_Success : IAPAckStatus_EBadParameter, response_span);
        } break;
        case IAPExtendedInterfaceCommandID_RequestProtocolVersion: {
            /* deprecated; the version RequestLingoProtocolVersion gives */
            check_ret(iap_span_append(response_span, (const uint8_t[]){1, 14}, 2), -IAPAckStatus_EOutOfResource);
            return IAPExtendedInterfaceCommandID_ReturnProtocolVersion;
        } break;
        case IAPExtendedInterfaceCommandID_RequestIPodName: {
            /* deprecated; General's RequestIPodName */
            check_ret(iap_platform_get_ipod_name(ctx, response_span), -IAPAckStatus_EOutOfResource);
            return IAPExtendedInterfaceCommandID_ReturnIPodName;
        } break;
        case IAPExtendedInterfaceCommandID_GetMonoDisplayImageLimits: {
            /* SetDisplayImage's images are not shown */
            alloc_response(IAPReturnMonoDisplayImageLimitsPayload);
            response->max_width    = 0;
            response->max_height   = 0;
            response->pixel_format = IAPArtworkPixelFormats_Mono;
            return IAPExtendedInterfaceCommandID_ReturnMonoDisplayImageLimits;
        } break;
        case IAPExtendedInterfaceCommandID_ResetDBSelectionHierarchy: {
            read_request(IAPResetDBSelectionHierarchyPayload);
            /* the library has music only, which it goes back to anyway */
            iap_platform_reset_db_selection(ctx);
            check_ret(request->selection == IAPResetDBSelectionHierarchySelection_Audio, -IAPAckStatus_EBadParameter);
            return ipod_ack_ext(command, IAPAckStatus_Success, response_span);
        } break;
        case IAPExtendedInterfaceCommandID_GetAudiobookSpeed: {
            alloc_response(IAPRetAudiobookSpeedPayload);
            response->speed = iap_platform_get_audiobook_speed(ctx);
            return IAPExtendedInterfaceCommandID_RetAudiobookSpeed;
        } break;
        case IAPExtendedInterfaceCommandID_GetIndexedPlayingTrackInfo: {
            read_request(IAPExtendedGetIndexedPlayingTrackInfoPayload);
            check_ret(swap_32(request->track_index) < iap_platform_get_track_count(ctx), -IAPAckStatus_EBadParameter);
            check_ret(response_span->size > sizeof(struct IAPExtendedRetIndexedPlayingTrackInfoPayload), -IAPAckStatus_EBadParameter);
            ((struct IAPExtendedRetIndexedPlayingTrackInfoPayload*)response_span->ptr)->type = request->type;
            switch(request->type) {
            case IAPExtendedIndexedPlayingTrackInfoType_TrackCapsInfo: {
                uint32_t                    length;
                uint32_t                    caps;
                uint16_t                    chapters;
                struct IAPPlatformTrackInfo info = {.total_ms = &length, .caps = &caps, .chapter_count = &chapters};
                check_ret(iap_platform_get_indexed_track_info(ctx, swap_32(request->track_index), &info), -IAPAckStatus_EBadParameter);
                alloc_response(IAPExtendedRetIndexedPlayingTrackInfoTrackCapsInfoPayload);
                response->track_caps     = swap_32(caps);
                response->track_total_ms = swap_32(length);
                response->chapter_count  = swap_16(chapters);
                return IAPExtendedInterfaceCommandID_ReturnIndexedPlayingTrackInfo;
            } break;
            case IAPExtendedIndexedPlayingTrackInfoType_PodcastName:
            case IAPExtendedIndexedPlayingTrackInfoType_TrackDescription:
            case IAPExtendedIndexedPlayingTrackInfoType_TrackSongLyrics:
                /* none of these the player has */
                return -IAPAckStatus_EBadParameter;
            case IAPExtendedIndexedPlayingTrackInfoType_TrackReleaseDate: {
                struct IAPDateTime          time;
                struct IAPPlatformTrackInfo info = {.release_date = &time};
                check_ret(iap_platform_get_indexed_track_info(ctx, swap_32(request->track_index), &info), -IAPAckStatus_EBadParameter);
                alloc_response(IAPExtendedRetIndexedPlayingTrackInfoTrackReleaseDatePayload);
                response->seconds = time.seconds;
                response->minutes = time.minute;
                response->hours   = time.hour;
                response->day     = time.day;
                response->month   = time.month;
                response->year    = swap_16(time.year);
                response->weekday = 0; /* TODO: set weekday? */
                return IAPExtendedInterfaceCommandID_ReturnIndexedPlayingTrackInfo;
            } break;
            case IAPExtendedIndexedPlayingTrackInfoType_TrackGenre: {
                alloc_response(IAPExtendedRetIndexedPlayingTrackInfoTrackGenrePayload);
                struct IAPPlatformTrackInfo info = {.genre = response_span};
                check_ret(iap_platform_get_indexed_track_info(ctx, swap_32(request->track_index), &info), -IAPAckStatus_EBadParameter);
                return IAPExtendedInterfaceCommandID_ReturnIndexedPlayingTrackInfo;
            } break;
            case IAPExtendedIndexedPlayingTrackInfoType_TrackComposer: {
                alloc_response(IAPExtendedRetIndexedPlayingTrackInfoTrackComposerPayload);
                struct IAPPlatformTrackInfo info = {.composer = response_span};
                check_ret(iap_platform_get_indexed_track_info(ctx, swap_32(request->track_index), &info), -IAPAckStatus_EBadParameter);
                return IAPExtendedInterfaceCommandID_ReturnIndexedPlayingTrackInfo;
            } break;
            case IAPExtendedIndexedPlayingTrackInfoType_TrackArtworkCount: {
                /* no counts at all for a track without art */
                const IAPBool art = iap_platform_track_has_art(ctx, swap_32(request->track_index));
                alloc_response_extra(IAPExtendedRetIndexedPlayingTrackInfoTrackArtworkCountPayload, art ? sizeof(response->data[0]) : 0);
                if(art) {
                    response->data[0].format = swap_16(IAP_ARTWORK_FORMAT_ID);
                    response->data[0].count  = swap_16(1);
                }
                return IAPExtendedInterfaceCommandID_ReturnIndexedPlayingTrackInfo;
            } break;
            default:
                warn("invalid request type 0x%02" PRIX8, request->type);
                return -IAPAckStatus_EBadParameter;
            }
        } break;
        case IAPExtendedInterfaceCommandID_GetArtworkFormats: {
            /* same as DisplayRemote::GetArtworkFormats */
            const int32_t ret = handle_command(ctx, IAPLingoID_DisplayRemote, IAPDisplayRemoteCommandID_GetArtworkFormats, request_span, response_span);
            check_ret(ret == IAPDisplayRemoteCommandID_RetArtworkFormats, ret);
            return IAPExtendedInterfaceCommandID_RetArtworkFormats;
        } break;
        case IAPExtendedInterfaceCommandID_GetTrackArtworkTimes: {
            const int32_t ret = put_artwork_times(ctx, request_span, response_span);
            check_ret(ret == 0, ret);
            return IAPExtendedInterfaceCommandID_RetTrackArtworkTimes;
        } break;
        case IAPExtendedInterfaceCommandID_GetTrackArtworkData: {
            const int32_t ret = start_artwork_data(ctx, request_span, iap_true);
            check_ret(ret == 0, ret);
            /* responded in send_artwork_chunk_cb, no need to do it here */
            response_span->ptr = NULL;
            return 0;
        } break;
        case IAPExtendedInterfaceCommandID_ResetDBSelection: {
            iap_platform_reset_db_selection(ctx);
            return ipod_ack_ext(command, IAPAckStatus_Success, response_span);
        } break;
        case IAPExtendedInterfaceCommandID_SelectDBRecord: {
            read_request(IAPSelectDBRecord);
            return select_db_record(ctx, command, request->type, swap_32(request->index), 0xFF, response_span);
        } break;
        case IAPExtendedInterfaceCommandID_SelectSortDBRecord: {
            read_request(IAPSelectSortDBRecordPayload);
            return select_db_record(ctx, command, request->type, swap_32(request->index), request->sort, response_span);
        } break;
        case IAPExtendedInterfaceCommandID_RetrieveCategorizedDatabaseRecords: {
            read_request(IAPRetrieveCategorizedDatabaseRecordsPayload);
            uint32_t total;
            check_ret(iap_platform_get_db_count(ctx, request->type, &total), -IAPAckStatus_EUnknownDatabaseOrSessionID);
            const uint32_t index = swap_32(request->index);
            uint32_t       count = swap_32(request->count);
            check_ret(index < total, -IAPAckStatus_EBadParameter);
            /* a count of -1 asks for every record from index on */
            if(count > total - index) {
                count = total - index;
            }
            if(count == 0) {
                /* none asked for, none sent */
                response_span->ptr = NULL;
                return 0;
            }
            end_artwork_and_records(ctx);
            ctx->db_record_type     = request->type;
            ctx->db_record_index    = index;
            ctx->db_record_end      = index + count;
            ctx->db_record_trans_id = ctx->handling_trans_id;
            check_ret(send_db_record_cb(ctx), -IAPAckStatus_ECommandFailed);
            /* responded in send_db_record_cb, no need to do it here */
            response_span->ptr = NULL;
            return 0;
        } break;
        case IAPExtendedInterfaceCommandID_GetNumberCategorizedDBRecords: {
            read_request(IAPGetNumberCategorizedDBRecordsPayload);
            uint32_t count;
            if(!iap_platform_get_db_count(ctx, request->type, &count)) {
                warn("unsupported type 0x%02" PRIX8, request->type);
                count = 0;
            }

            alloc_response(IAPReturnNumberCategorizedDBRecordsPayload);
            response->count = swap_32(count);
            return IAPExtendedInterfaceCommandID_ReturnNumberCategorizedDBRecords;
        } break;
        case IAPExtendedInterfaceCommandID_GetPlayStatus: {
            struct IAPPlatformPlayStatus status;
            check_ret(iap_platform_get_play_status(ctx, &status), -IAPAckStatus_ECommandFailed);
            alloc_response(IAPExtendedRetPlayStatusPayload);
            /* the states it has are stopped, playing and paused: a scan plays */
            const IAPBool scanning   = status.state == IAPIPodStatePlayStatus_FastForward || status.state == IAPIPodStatePlayStatus_FastRewind;
            response->state          = scanning ? IAPIPodStatePlayStatus_Playing : status.state;
            response->track_pos_ms   = swap_32(status.track_pos_ms);
            response->track_total_ms = swap_32(status.track_total_ms);
            return IAPExtendedInterfaceCommandID_ReturnPlayStatus;
        } break;
        case IAPExtendedInterfaceCommandID_GetCurrentPlayingTrackIndex: {
            struct IAPPlatformPlayStatus status;
            check_ret(iap_platform_get_play_status(ctx, &status), -IAPAckStatus_ECommandFailed);
            alloc_response(IAPReturnCurrentPlayingTrackIndexPayload);
            response->index = swap_32(status.state == IAPIPodStatePlayStatus_PlaybackStopped ? (uint32_t)-1 : status.track_index);
            return IAPExtendedInterfaceCommandID_ReturnCurrentPlayingTrackIndex;
        } break;
        case IAPExtendedInterfaceCommandID_GetIndexedPlayingTrackTitle: {
            read_request(IAPGetIndexedPlayingTrackStringPayload);
            struct IAPPlatformTrackInfo info = {.title = response_span};
            check_ret(iap_platform_get_indexed_track_info(ctx, swap_32(request->index), &info), -IAPAckStatus_ECommandFailed);
            return IAPExtendedInterfaceCommandID_ReturnIndexedPlayingTrackTitle;
        } break;
        case IAPExtendedInterfaceCommandID_GetIndexedPlayingTrackArtistName: {
            read_request(IAPGetIndexedPlayingTrackStringPayload);
            struct IAPPlatformTrackInfo info = {.artist = response_span};
            check_ret(iap_platform_get_indexed_track_info(ctx, swap_32(request->index), &info), -IAPAckStatus_ECommandFailed);
            return IAPExtendedInterfaceCommandID_ReturnIndexedPlayingTrackArtistName;
        } break;
        case IAPExtendedInterfaceCommandID_GetIndexedPlayingTrackAlbumName: {
            read_request(IAPGetIndexedPlayingTrackStringPayload);
            struct IAPPlatformTrackInfo info = {.album = response_span};
            check_ret(iap_platform_get_indexed_track_info(ctx, swap_32(request->index), &info), -IAPAckStatus_ECommandFailed);
            return IAPExtendedInterfaceCommandID_ReturnIndexedPlayingTrackAlbumName;
        } break;
        case IAPExtendedInterfaceCommandID_SetPlayStatusChangeNotification: {
            /* the four-byte mask, or one byte: 0 or 1 */
            if(request_span->size >= sizeof(struct IAPSetPlayStatusChangeNotification4BytesPayload)) {
                read_request(IAPSetPlayStatusChangeNotification4BytesPayload);
                ctx->enabled_notifications_4 = play_stage_change_notification_set_mask_to_type_mask(swap_32(request->mask));
            } else {
                read_request(IAPSetPlayStatusChangeNotification1BytePayload);
                check_ret(request->enable <= 1, -IAPAckStatus_EBadParameter);
                ctx->notifications_4 = 0;
                if(request->enable) {
                    ctx->enabled_notifications_4 = 1 << IAPStatusChangeNotificationType_PlaybackStopped |
                                                   1 << IAPStatusChangeNotificationType_TrackIndex |
                                                   1 << IAPStatusChangeNotificationType_PlaybackFEWSeekStop |
                                                   1 << IAPStatusChangeNotificationType_PlaybackREWSeekStop |
                                                   1 << IAPStatusChangeNotificationType_TrackTimeOffsetMSec |
                                                   1 << IAPStatusChangeNotificationType_ChapterIndex;
                } else {
                    ctx->enabled_notifications_4 = 0;
                }
            }
            return ipod_ack_ext(command, IAPAckStatus_Success, response_span);
        } break;
        case IAPExtendedInterfaceCommandID_PlayCurrentSelection: {
            read_request(IAPPlayCurrentSelectionPayload);
            const uint32_t index = swap_32(request->track_index);
            if(index != 0xFFFFFFFF) {
                check_ret(iap_platform_select_db_record(ctx, IAPDatabaseType_Track, index, 0xFF), -IAPAckStatus_EBadParameter);
            }
            const struct IAPPlatformPendingControl pending = {
                .req_command = command,
                .ack_command = IAPExtendedInterfaceCommandID_IPodAck,
                .trans_id    = ctx->handling_trans_id,
                .lingo       = lingo,
            };
            iap_platform_control(ctx, IAPPlatformControl_Play, pending);
            response_span->ptr = NULL;
            return 0;
        } break;
        case IAPExtendedInterfaceCommandID_PlayControl: {
            read_request(IAPPlayControlPayload);
            static const int enum_table[][2] = {
                {IAPPlayControlCode_TogglePlayPause, IAPPlatformControl_TogglePlayPause},
                {IAPPlayControlCode_Stop, IAPPlatformControl_Stop},
                {IAPPlayControlCode_NextTrack, IAPPlatformControl_Next},
                {IAPPlayControlCode_PrevTrack, IAPPlatformControl_Prev},
                {IAPPlayControlCode_StartFF, IAPPlatformControl_StartFF},
                {IAPPlayControlCode_StartRew, IAPPlatformControl_StartRew},
                {IAPPlayControlCode_EndFFRew, IAPPlatformControl_EndFFRew},
                {IAPPlayControlCode_Next, IAPPlatformControl_NextChapter},
                {IAPPlayControlCode_Prev, IAPPlatformControl_PrevChapter},
                {IAPPlayControlCode_Play, IAPPlatformControl_Play},
                {IAPPlayControlCode_Pause, IAPPlatformControl_Pause},
                {IAPPlayControlCode_NextChapter, IAPPlatformControl_NextChapter},
                {IAPPlayControlCode_PrevChapter, IAPPlatformControl_PrevChapter},
                {IAPPlayControlCode_ResumeIPod, -1},
            };
            int control = -1;
            for(size_t i = 0; i < array_size(enum_table); i += 1) {
                if(enum_table[i][0] == request->code) {
                    control = enum_table[i][1];
                    break;
                }
            }
            if(control >= 0) {
                const struct IAPPlatformPendingControl pending = {
                    .req_command = command,
                    .ack_command = IAPExtendedInterfaceCommandID_IPodAck,
                    .trans_id    = ctx->handling_trans_id,
                    .lingo       = lingo,
                };
                iap_platform_control(ctx, control, pending);
                response_span->ptr = NULL;
                return 0;
            }
            /* ResumeIPod and the reserved codes */
            return ipod_ack_ext(command, IAPAckStatus_EBadParameter, response_span);
        } break;
        case IAPExtendedInterfaceCommandID_GetShuffle: {
            alloc_response(IAPReturnShufflePayload);
            check_ret(iap_platform_get_shuffle_setting(ctx, &response->mode), -IAPAckStatus_ECommandFailed);
            return IAPExtendedInterfaceCommandID_ReturnShuffle;
        } break;
        case IAPExtendedInterfaceCommandID_SetShuffle: {
            /* restore_on_exit is optional, so the payload may be one byte */
            uint8_t mode, restore_on_exit = 0;
            check_ret(iap_span_read_8(request_span, &mode), -IAPAckStatus_EBadParameter);
            iap_span_read_8(request_span, &restore_on_exit);
            /* off or tracks; the player has no album shuffle */
            check_ret(mode <= IAPIPodStateShuffleSettingState_Tracks, -IAPAckStatus_EBadParameter);
            check_ret(iap_platform_set_shuffle_setting(ctx, mode, restore_on_exit != 0), -IAPAckStatus_ECommandFailed);
            return ipod_ack_ext(command, IAPAckStatus_Success, response_span);
        } break;
        case IAPExtendedInterfaceCommandID_GetRepeat: {
            alloc_response(IAPReturnRepeatPayload);
            check_ret(iap_platform_get_repeat_setting(ctx, &response->mode), -IAPAckStatus_ECommandFailed);
            return IAPExtendedInterfaceCommandID_ReturnRepeat;
        } break;
        case IAPExtendedInterfaceCommandID_SetRepeat: {
            uint8_t mode, restore_on_exit = 0;
            check_ret(iap_span_read_8(request_span, &mode), -IAPAckStatus_EBadParameter);
            iap_span_read_8(request_span, &restore_on_exit);
            check_ret(mode <= IAPIPodStateRepeatSettingState_All, -IAPAckStatus_EBadParameter);
            check_ret(iap_platform_set_repeat_setting(ctx, mode, restore_on_exit != 0), -IAPAckStatus_ECommandFailed);
            return ipod_ack_ext(command, IAPAckStatus_Success, response_span);
        } break;
        case IAPExtendedInterfaceCommandID_SetDisplayImage: {
            /* TODO: pass downloaded image to user */
            return ipod_ack_ext(command, IAPAckStatus_Success, response_span);
        } break;
        case IAPExtendedInterfaceCommandID_GetNumPlayingTracks: {
            struct IAPPlatformPlayStatus status;
            check_ret(iap_platform_get_play_status(ctx, &status), -IAPAckStatus_ECommandFailed);
            alloc_response(IAPRetNumPlayingTracksPayload);
            response->num_playing_tracks = swap_32(status.track_count);
            return IAPExtendedInterfaceCommandID_ReturnNumPlayingTracks;
        } break;
        case IAPExtendedInterfaceCommandID_SetCurrentPlayingTrack: {
            read_request(IAPSetCurrentPlayingTrackPayload);
            check_ret(iap_platform_set_playing_track(ctx, swap_32(request->index)), -IAPAckStatus_ECommandFailed);
            return ipod_ack_ext(command, IAPAckStatus_Success, response_span);
        } break;
        case IAPExtendedInterfaceCommandID_GetColorDisplayImageLimits: {
            alloc_response(IAPColorDisplayImageLimit);
            response->max_width    = 0;
            response->max_height   = 0;
            response->pixel_format = IAPArtworkPixelFormats_RGB565LE;
            return IAPExtendedInterfaceCommandID_ReturnColorDisplayImageLimits;
        } break;
        }
        break;
    case IAPLingoID_DigitalAudio:
        switch(command) {
        case IAPDigitalAudioCommandID_AccessoryAck: {
            read_request(IAPAccAckPayload);
            response_span->ptr = NULL;
            if(request->id == IAPDigitalAudioCommandID_TrackNewAudioAttributes) {
                check_ret(ctx->waiting_for_audio_attrs_ack, 0, "unexpected ack");
                check_ret(ctx->handling_trans_id == ctx->audio_attrs_trans_id, 0, "stale ack");
                ctx->waiting_for_audio_attrs_ack = iap_false;
                iap_platform_on_audio_attrs_ack(ctx, request->status == IAPAckStatus_Success);
            }
            check_ret(request->status == IAPAckStatus_Success, 0);
            return 0;
        } break;
        case IAPDigitalAudioCommandID_RetAccessorySampleRateCaps: {
            check_ret(iap_platform_on_acc_samprs_received(ctx, request_span), -IAPAckStatus_ECommandFailed);
            response_span->ptr = NULL; /* no response */
            return 0;
        } break;
        }
        break;
    case IAPLingoID_Storage:
        switch(command) {
        case IAPStorageCommandID_GetIPodCaps: {
            uint64_t total, avail;
            check_ret(iap_platform_get_storage_space(ctx, &total, &avail), -IAPAckStatus_ECommandFailed);
            alloc_response(IAPIPodRetIPodCapsPayload);
            memset(response, 0, sizeof(*response));
            response->total_space    = swap_64(total);
            response->max_file_size  = swap_32(64 * 1024);
            response->max_write_size = swap_16(512);
            response->major_version  = 1; /* RequestLingoProtocolVersion's */
            response->minor_version  = 2;
            return IAPStorageCommandID_RetIPodCaps;
        } break;
        case IAPStorageCommandID_GetIPodFreeSpace: {
            uint64_t total, avail;
            check_ret(iap_platform_get_storage_space(ctx, &total, &avail), -IAPAckStatus_ECommandFailed);
            alloc_response(IAPRetIPodFreeSpacePayload);
            response->free_space = swap_64(avail);
            return IAPStorageCommandID_RetIPodFreeSpace;
        } break;
        }
        break;
    }

    return -IAPAckStatus_EUnknownID;
}

static IAPBool send_sample_rate_caps_cb(struct IAPContext* ctx);
static IAPBool send_acc_info_caps_cb(struct IAPContext* ctx);
static IAPBool send_volume_cb(struct IAPContext* ctx);

static IAPBool transition_idps_to_auth_cb(struct IAPContext* ctx) {
    print("starting accessory authentication");
    ctx->phase           = IAPPhase_Auth;
    ctx->auth_challenged = iap_false;
    check_ret(_iap_send_packet(ctx, IAPLingoID_General, IAPGeneralCommandID_GetAccessoryAuthenticationInfo, _iap_next_trans_id(ctx), _iap_get_buffer_for_send_payload(ctx).ptr), iap_false);
    return iap_true;
}

static int32_t handle_in_connected(struct IAPContext* ctx, uint8_t lingo, uint16_t command, struct IAPSpan* request_span, struct IAPSpan* response_span) {
    switch(lingo) {
    case IAPLingoID_General:
        switch(command) {
        case IAPGeneralCommandID_IdentifyDeviceLingoes: {
            read_request(IAPIdentifyDeviceLingoesPayload);
            ctx->lingoes        = swap_32(request->lingoes_bits);
            ctx->idps_lingoes   = 0;
            ctx->acc_info_caps  = 0;
            ctx->acc_info_asked = 0;
            switch(swap_32(request->options) & IAPIdentifyDeviceLingoesOptions_AuthMask) {
            case IAPIdentifyDeviceLingoesOptions_NoAuth:
                /* The rates are asked for once authenticating, so digital
                 * audio without authentication would never hear one: one
                 * with a device ID is authenticated all the same, as
                 * ipod-gadget does. Any other is asked about itself at
                 * once, as the serial side asks, then for its rates if
                 * it takes digital audio. */
                if((ctx->lingoes & IAPIdentifyDeviceLingoesLingoBits_DigitalAudio) && request->device_id != 0) {
                    ctx->on_send_complete = transition_idps_to_auth_cb;
                } else {
                    ctx->on_send_complete = send_acc_info_caps_cb;
                }
                break;
            /* deferred is "when the iPod asks", which may be now */
            case IAPIdentifyDeviceLingoesOptions_DeferAuth:
            case IAPIdentifyDeviceLingoesOptions_ImmediateAuth:
                ctx->on_send_complete = transition_idps_to_auth_cb;
                break;
            }
            return ipod_ack(command, IAPAckStatus_Success, response_span, IAPGeneralCommandID_IPodAck);
        } break;
        case IAPGeneralCommandID_StartIDPS: {
            ctx->lingoes      = 0;
            ctx->idps_lingoes = 0;
            ctx->phase        = IAPPhase_IDPS;
            return ipod_ack(command, IAPAckStatus_Success, response_span, IAPGeneralCommandID_IPodAck);
        } break;
        }
        break;
    }
    return -IAPAckStatus_EBadParameter;
}

static int32_t handle_in_idps(struct IAPContext* ctx, uint8_t lingo, uint16_t command, struct IAPSpan* request_span, struct IAPSpan* response_span) {
    switch(lingo) {
    case IAPLingoID_General:
        switch(command) {
        case IAPGeneralCommandID_SetFIDTokenValues: {
            const int ret = _iap_hanlde_set_fid_token_values(ctx, request_span, response_span);
            check_ret(ret == 0, ret);
            return IAPGeneralCommandID_AckFIDTokenValues;
        } break;
        case IAPGeneralCommandID_EndIDPS: {
            read_request(IAPEndIDPSPayload);
            /* an abandon is followed by IdentifyDeviceLingoes */
            if(request->status == IAPEndIDPSStatus_Abort) {
                ctx->phase = IAPPhase_Connected;
                alloc_response(IAPIDPSStatusPayload);
                response->status = IAPIDPSStatus_Aborted;
                return IAPGeneralCommandID_IDPSStatus;
            }
            check_ret(request->status == IAPEndIDPSStatus_Success, -IAPAckStatus_ECommandFailed);
            ctx->on_send_complete = transition_idps_to_auth_cb;
            alloc_response(IAPIDPSStatusPayload);
            response->status = IAPIDPSStatus_Success;
            return IAPGeneralCommandID_IDPSStatus;
        } break;
        }
        break;
    }
    return -IAPAckStatus_EBadParameter;
}

static IAPBool send_auth_challenge_sig_cb(struct IAPContext* ctx) {
    check_ret(ctx->phase == IAPPhase_Auth, iap_false);
    struct IAPSpan request_span = _iap_get_buffer_for_send_payload(ctx);
    if(ctx->auth_major == 1) {
        struct IAPGetAccAuthSigPayload1p0* request = iap_span_alloc(&request_span, sizeof(*request));
        check_ret(request != NULL, iap_false);
        iap_platform_get_random(ctx, request->challenge, sizeof(request->challenge));
        request->retry = 1;
    } else {
        struct IAPGetAccAuthSigPayload2p0* request = iap_span_alloc(&request_span, sizeof(*request));
        check_ret(request != NULL, iap_false);
        /* random, as the accessory is to sign a challenge it can't have
         * signed before: see RetAccessoryAuthenticationSignature */
        iap_platform_get_random(ctx, request->challenge, sizeof(request->challenge));
        request->retry = 1;
    }
    check_ret(_iap_send_packet(ctx, IAPLingoID_General, IAPGeneralCommandID_GetAccessoryAuthenticationSignature, _iap_next_trans_id(ctx), request_span.ptr), iap_false);
    ctx->auth_challenged = iap_true;
    /* The accessory is served from here on, as an iPod does once the
     * certificate is in: a car (Renault Megane III) signs only a minute
     * later, and opens its audio stream only once the rates are asked */
    ctx->on_send_complete = ctx->lingoes & IAPIdentifyDeviceLingoesLingoBits_DisplayRemote ? send_volume_cb
                          : ctx->lingoes != 0                                            ? send_acc_info_caps_cb
                                                                                         : send_sample_rate_caps_cb;
    return iap_true;
}

static IAPBool send_sample_rate_caps_cb(struct IAPContext* ctx) {
    struct IAPSpan request = _iap_get_buffer_for_send_payload(ctx);
    check_ret(_iap_send_packet(ctx, IAPLingoID_DigitalAudio, IAPDigitalAudioCommandID_GetAccessorySampleRateCaps, _iap_next_trans_id(ctx), request.ptr), iap_false);
    return iap_true;
}

/* A Display Remote that identified by IdentifyDeviceLingoes is told the
 * volume once its certificate is in, unasked, as RetIPodStateInfo: a speaker
 * dock that never subscribes plays nothing until told. Trap: a
 * RemoteEventNotification it did not subscribe to makes the dock reset the
 * bus. */
static IAPBool send_volume_cb(struct IAPContext* ctx) {
    struct IAPPlatformVolumeStatus status;
    check_ret(iap_platform_get_volume(ctx, &status), iap_false);
    struct IAPSpan                    request = _iap_get_buffer_for_send_payload(ctx);
    struct IAPIPodStateVolumePayload* payload = iap_span_alloc(&request, sizeof(*payload));
    check_ret(payload != NULL, iap_false);
    payload->type       = IAPIPodStateType_Volume;
    payload->mute_state = status.muted;
    payload->ui_volume  = status.volume;
    check_ret(_iap_send_packet(ctx, IAPLingoID_DisplayRemote, IAPDisplayRemoteCommandID_RetIPodStateInfo, _iap_next_trans_id(ctx), request.ptr), iap_false);
    ctx->on_send_complete = send_acc_info_caps_cb;
    return iap_true;
}

/* An accessory that identified by IdentifyDeviceLingoes is asked what it
 * can say about itself, as the serial side asks one, then for its rates if
 * it authenticates or takes digital audio; each RetAccessoryInfo then
 * asks for the next item it offers. */
static IAPBool send_acc_info_caps_cb(struct IAPContext* ctx) {
    struct IAPSpan               request = _iap_get_buffer_for_send_payload(ctx);
    struct IAPGetAccInfoPayload* payload = iap_span_alloc(&request, sizeof(*payload));
    check_ret(payload != NULL, iap_false);
    payload->type        = IAPAccInfoType_AccInfoCaps;
    ctx->acc_info_asked |= 1 << IAPAccInfoType_AccInfoCaps;
    check_ret(_iap_send_packet(ctx, IAPLingoID_General, IAPGeneralCommandID_GetAccessoryInfo, _iap_next_trans_id(ctx), request.ptr), iap_false);
    if(ctx->phase != IAPPhase_Connected || (ctx->lingoes & IAPIdentifyDeviceLingoesLingoBits_DigitalAudio)) {
        ctx->on_send_complete = send_sample_rate_caps_cb;
    }
    return iap_true;
}

static int32_t handle_in_auth(struct IAPContext* ctx, uint8_t lingo, uint16_t command, struct IAPSpan* request_span, struct IAPSpan* response_span) {
    switch(lingo) {
    case IAPLingoID_General:
        switch(command) {
        case IAPGeneralCommandID_RetAccessoryAuthenticationInfo: {
            /* 1.0 is the version alone, with no certificate to collect */
            struct IAPSpan                         peek    = *request_span;
            const struct IAPRetAccAuthInfoPayload* version = iap_span_read(&peek, sizeof(*version));
            check_ret(version != NULL, -IAPAckStatus_EBadParameter);
            ctx->auth_major = version->protocol_major;
            if(version->protocol_major != 1 && version->protocol_major != 2) {
                warn("unsupported auth version %u.%u", version->protocol_major, version->protocol_minor);
                alloc_response(IAPAckAccAuthInfoPayload);
                response->status = IAPAckAccAuthInfoStatus_Unsupported;
                return IAPGeneralCommandID_AckAccessoryAuthenticationInfo;
            }
            if(version->protocol_major == 1) {
                print("accessory auth 1.0");
                ctx->on_send_complete = send_auth_challenge_sig_cb;
                alloc_response(IAPAckAccAuthInfoPayload);
                response->status = IAPAckAccAuthInfoStatus_Supported;
                return IAPGeneralCommandID_AckAccessoryAuthenticationInfo;
            }
            read_request(IAPRetAccAuthInfoPayload2p0);
            print("accessory cert %" PRIu8 "/%" PRIu8, request->cert_current_section_index, request->cert_max_section_index);
            /* iap_platform_dump_hex(request->ptr, request->size); */
            if(request->cert_current_section_index < request->cert_max_section_index) {
                return ipod_ack(command, IAPAckStatus_Success, response_span, IAPGeneralCommandID_IPodAck);
            } else {
                ctx->on_send_complete = send_auth_challenge_sig_cb;
                alloc_response(IAPAckAccAuthInfoPayload);
                response->status = IAPAckAccAuthInfoStatus_Supported;
                return IAPGeneralCommandID_AckAccessoryAuthenticationInfo;
            }
        } break;
        case IAPGeneralCommandID_RetAccessoryAuthenticationSignature: {
            /* The signature is accepted without being checked. To
             * authenticate the accessory, verify it here: it signs the
             * challenge sent by send_auth_challenge_sig_cb() with the key of
             * the certificate sent in RetAccessoryAuthenticationInfo, which
             * would have to be kept, and checked against Apple's CA. */
            print("accessory signature");
            /* iap_platform_dump_hex(request->ptr, request->size); */

            alloc_response(IAPAckAccAuthSigPayload);
            response->status = IAPAckStatus_Success;

            ctx->phase = IAPPhase_Authed;

            return IAPGeneralCommandID_AckAccessoryAuthenticationStatus;
        } break;
        }
        break;
    }
    return -IAPAckStatus_EBadParameter;
}

static int32_t build_ipod_ack_response(uint8_t lingo, uint16_t command, uint8_t status, struct IAPSpan* response_span) {
    static int32_t ack_commmand_ids[] = {
        IAPGeneralCommandID_IPodAck,
        -1,
        IAPSimpleRemoteCommandID_IPodAck,
        IAPDisplayRemoteCommandID_IPodAck,
        IAPExtendedInterfaceCommandID_IPodAck,
        -1,
        IAPUSBHostModeCommandID_IPodAck,
        -1,
        -1,
        IAPSportsCommandID_IPodAck,
        IAPDigitalAudioCommandID_IPodAck,
        -1,
        IAPStorageCommandID_IPodAck,
        IAPIPodOutCommandID_IPodAck,
        IAPLocationCommandID_IPodAck,
    };
    check_ret(lingo < array_size(ack_commmand_ids) && ack_commmand_ids[lingo] >= 0, -1);
    switch(lingo) {
    case IAPLingoID_General:
    case IAPLingoID_SimpleRemote:
    case IAPLingoID_DisplayRemote:
    case IAPLingoID_USBHostMode:
    case IAPLingoID_Sports:
    case IAPLingoID_DigitalAudio:
    case IAPLingoID_IPodOut:
    case IAPLingoID_Location: {
        alloc_response(IAPIPodAckPayload);
        response->id     = command;
        response->status = status;
    } break;
    case IAPLingoID_ExtendedInterface: {
        alloc_response(IAPExtendedIPodAckPayload);
        response->id     = swap_16(command);
        response->status = status;
    } break;
    case IAPLingoID_Storage: {
        alloc_response(IAPStorageIPodAckPayload);
        response->id     = command;
        response->status = status;
        response->handle = -1; /* TODO: set proper handle */
    } break;
    }
    return ack_commmand_ids[lingo];
}

IAPBool _iap_feed_packet(struct IAPContext* ctx, const uint8_t* const data, const size_t size) {
    union {
        uint8_t  u8;
        uint16_t u16;
    } buf;
    struct IAPSpan span = {(uint8_t*)data, size};

    /* read sof byte */
    check_ret(iap_span_read_8(&span, &buf.u8), iap_false);
    if(buf.u8 == IAP_SYNC_BYTE) {
        /* skip sync byte */
        check_ret(iap_span_read_8(&span, &buf.u8), iap_false);
    }
    check_ret(buf.u8 == IAP_SOF_BYTE, iap_false, "%x != %x", buf.u8, IAP_SOF_BYTE);
    const uint8_t* const checksum_range_begin = span.ptr;
    /* read size */
    check_ret(iap_span_read_8(&span, &buf.u8), iap_false);
    size_t length;
    if(buf.u8 == 0) {
        /* long packet */
        check_ret(iap_span_read_16(&span, &buf.u16), iap_false);
        length = buf.u16;
    } else {
        length = buf.u8;
    }
    /* we have length, strip span so that it contains lingo,command,payload */
    check_ret(span.size >= length + 1 /* checksum */, iap_false);
    span.size = length;
    /* verify checksum */
    const uint8_t* const checksum_range_end = span.ptr + span.size + 1 /* checksum */;
    uint8_t              checksum           = 0;
    for(const uint8_t* ptr = checksum_range_begin; ptr < checksum_range_end; ptr += 1) {
        checksum += *ptr;
    }
    check_ret(checksum == 0, iap_false);
    /* read lingo id */
    check_ret(iap_span_read_8(&span, &buf.u8), iap_false);
    uint8_t lingo = buf.u8;
    /* read command id */
    uint16_t command;
    if(lingo == IAPLingoID_ExtendedInterface) {
        check_ret(iap_span_read_16(&span, &buf.u16), iap_false);
        command = buf.u16;
    } else {
        check_ret(iap_span_read_8(&span, &buf.u8), iap_false);
        command = buf.u8;
    }

    /* now span contains only payload */

    /* request handling */
    /* An accessory may identify again at any time, e.g. after resetting
     * its own iAP stack, and the way it identifies decides whether it
     * uses transaction IDs. Start over from the connected phase. */
    const IAPBool identify = lingo == IAPLingoID_General &&
                             (command == IAPGeneralCommandID_StartIDPS ||
                              command == IAPGeneralCommandID_IdentifyDeviceLingoes);
    if(identify) {
        if(command == IAPGeneralCommandID_StartIDPS) {
            ctx->trans_id_support = TransIDSupported;
        } else {
            ctx->trans_id_support  = TransIDNotSupported;
            ctx->handling_trans_id = -1;
        }
        ctx->phase                       = IAPPhase_Connected;
        ctx->enabled_notifications_3     = 0;
        ctx->enabled_notifications_4     = 0;
        ctx->waiting_for_audio_attrs_ack = iap_false;
        ctx->on_send_complete            = NULL;
        if(ctx->artwork.valid) {
            iap_platform_close_artwork(ctx, &ctx->artwork);
            ctx->artwork.valid = iap_false;
        }
    } else if(ctx->trans_id_support == TransIDUnknown) {
        warn("the first command(%02X:%04X) must be StartIDPS or IdentifyDeviceLingoes", lingo, command);
        return iap_false;
    }
    if(ctx->trans_id_support == TransIDSupported) {
        check_ret(iap_span_read_16(&span, &buf.u16), iap_false);
        ctx->handling_trans_id = buf.u16;
    }

    if(ctx->opts.enable_packet_dump) {
        IAP_LOGF("==== acc ====");
        _iap_dump_packet(lingo, command, ctx->handling_trans_id, span);
    }

    struct IAPSpan response = _iap_get_buffer_for_send_payload(ctx);
    int32_t        ret      = handle_command(ctx, lingo, command, &span, &response);
    if(response.ptr == NULL) {
        /* handler disabled response */
        return iap_true;
    }
    if(ret >= 0) {
        /* handled successfully */
        goto respond;
    }
    if(ret != -IAPAckStatus_EUnknownID) {
        /* handled, but error */
        goto error_ack;
    }

    /* not a standard request, try authentication handlers */
    ret      = -IAPAckStatus_EBadParameter;
    response = _iap_get_buffer_for_send_payload(ctx);
    switch(ctx->phase) {
    case IAPPhase_Connected:
        ret = handle_in_connected(ctx, lingo, command, &span, &response);
        break;
    case IAPPhase_IDPS:
        ret = handle_in_idps(ctx, lingo, command, &span, &response);
        break;
    case IAPPhase_Auth:
        ret = handle_in_auth(ctx, lingo, command, &span, &response);
        break;
    }
    if(response.ptr == NULL) {
        /* handler disabled response */
        return iap_true;
    }
    if(ret >= 0) {
        /* handled successfully */
        goto respond;
    }
error_ack:
    /* handling failed, replace response with ipod ack */
    warn("command handling failed 0x%02X(%s):0x%04X", lingo, _iap_lingo_str(lingo), command);
    response = _iap_get_buffer_for_send_payload(ctx);
    ret      = build_ipod_ack_response(lingo, command, -ret, &response);
    check_ret(ret >= 0, iap_false);
respond:
    check_ret(_iap_send_packet(ctx, lingo, ret, ctx->handling_trans_id, response.ptr), iap_false);
    return iap_true;
}

struct IAPSpan _iap_get_buffer_for_send_payload(struct IAPContext* ctx) {
    const size_t header_size = 1 /* sof */ +
                               3 /* long format length */ +
                               1 /* lingo */ +
                               2 /* largest command id */ +
                               2 /* trans id */;
    const size_t footer_size = 1 /* checksum */;

    struct IAPSpan buf = {ctx->send_buf + header_size, SEND_BUFFER_SIZE - header_size - footer_size};
    return buf;
}

int32_t _iap_next_trans_id(struct IAPContext* ctx) {
    if(ctx->trans_id_support == TransIDSupported) {
        return ctx->trans_id += 1;
    } else {
        return -1;
    }
}

IAPBool _iap_send_packet(struct IAPContext* ctx, uint8_t lingo, uint16_t command, int32_t trans_id, uint8_t* final_ptr) {
    uint8_t* ptr          = _iap_get_buffer_for_send_payload(ctx).ptr;
    size_t   payload_size = final_ptr - ptr;

    if(ctx->opts.enable_packet_dump) {
        IAP_LOGF("==== dev ====");
        struct IAPSpan payload_span = {
            .ptr  = _iap_get_buffer_for_send_payload(ctx).ptr,
            .size = payload_size,
        };
        _iap_dump_packet(lingo, command, trans_id, payload_span);
    }

#define pack_8(val) \
    ptr -= 1;       \
    *(uint8_t*)ptr = val;
#define pack_16(val) \
    ptr -= 2;        \
    *(uu16*)ptr = swap_16(val);

    /* fill header in reverse order */
    /* trans id */
    if(trans_id >= 0) {
        pack_16(trans_id);
    }
    /* command id */
    if(lingo == IAPLingoID_ExtendedInterface) {
        pack_16(command);
    } else {
        pack_8(command);
    }
    /* lingo */
    pack_8(lingo);
    /* length */
    const uint16_t length = 1 /*lingo*/ + (lingo == IAPLingoID_ExtendedInterface ? 2 : 1) /*command*/ + (trans_id >= 0 ? 2 : 0) + payload_size;
    if(length <= 0xFC) {
        pack_8(length);
    } else {
        pack_16(length);
        pack_8(0);
    }
    /* sof */
    pack_8(IAP_SOF_BYTE);

    /* set checksum */
    uint8_t checksum = 0;
    for(uint8_t* p = ptr + 1 /* exclude sof byte */; p < final_ptr; p += 1) {
        checksum += *p;
    }
    checksum *= -1;
    *final_ptr = checksum;

    check_ret(_iap_send_hid_reports(ctx, ptr - ctx->send_buf, final_ptr - ctx->send_buf + 1 /* include checksum */), iap_false);
    return iap_true;
}

static IAPBool push_active_event(struct IAPContext* ctx, struct IAPActiveEvent event) {
    if(!ctx->send_busy) {
        check_ret(event.callback(ctx, &event), iap_false);
        return iap_true;
    }

    for(size_t i = 0; i < array_size(ctx->active_events); i += 1) {
        if(ctx->active_events[i].callback == NULL) {
            ctx->active_events[i] = event;
            return iap_true;
        }
    }
    return iap_false;
}

/* An ack is owed only for an announcement that went out, and only the latest
 * one's transaction is taken: a late ack for an earlier rate must not pass
 * for this one's */
static IAPBool process_select_sampr(struct IAPContext* ctx, struct IAPActiveEvent* event) {
    if(ctx->waiting_for_audio_attrs_ack) {
        IAP_ERRORF("another sampr request pending");
    }

    struct IAPSpan                            request_span = _iap_get_buffer_for_send_payload(ctx);
    struct IAPTrackNewAudioAttributesPayload* request      = iap_span_alloc(&request_span, sizeof(*request));
    check_ret(request != NULL, iap_false);
    request->sample_rate       = swap_32(event->sampr);
    request->sound_check       = 0;
    request->volume_adjustment = 0;
    const int32_t trans_id     = _iap_next_trans_id(ctx);
    check_ret(_iap_send_packet(ctx, IAPLingoID_DigitalAudio, IAPDigitalAudioCommandID_TrackNewAudioAttributes, trans_id, request_span.ptr), iap_false);
    ctx->audio_attrs_trans_id        = trans_id;
    ctx->waiting_for_audio_attrs_ack = iap_true;
    return iap_true;
}

IAPBool iap_select_sampr(struct IAPContext* ctx, uint32_t sampr) {
    struct IAPActiveEvent event = {
        .callback = process_select_sampr,
        .sampr    = sampr,
    };
    check_ret(push_active_event(ctx, event), iap_false);
    return iap_true;
}

static IAPBool process_control_response(struct IAPContext* ctx, struct IAPActiveEvent* event) {
    struct IAPSpan                          request_span = _iap_get_buffer_for_send_payload(ctx);
    const struct IAPPlatformPendingControl* ctrl         = &event->control_response.control;
    const uint8_t                           status       = event->control_response.result ? IAPAckStatus_Success : IAPAckStatus_ECommandFailed;
    if(ctrl->lingo == IAPLingoID_ExtendedInterface) {
        ipod_ack_ext(ctrl->req_command, status, &request_span);
    } else {
        ipod_ack(ctrl->req_command, status, &request_span, ctrl->ack_command);
    }
    check_ret(_iap_send_packet(ctx, ctrl->lingo, ctrl->ack_command, ctrl->trans_id, request_span.ptr), iap_false);
    return iap_true;
}

IAPBool iap_control_response(struct IAPContext* ctx, struct IAPPlatformPendingControl pending, IAPBool result) {
    struct IAPActiveEvent event = {
        .callback         = process_control_response,
        .control_response = {pending, result},
    };
    if(pending.lingo == IAPLingoID_SimpleRemote && pending.req_command == IAPSimpleRemoteCommandID_ContextButtonStatus) {
        /* no response */
        return iap_true;
    }
    check_ret(push_active_event(ctx, event), iap_false);

    return iap_true;
}

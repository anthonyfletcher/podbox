#pragma once
#include <stddef.h>
#include <stdint.h>

#include "datetime.h"
#include "span.h"
#include "spec/iap.h"

#ifdef __cplusplus
extern "C" {
#endif

struct IAPContext;

/* iap_platform_malloc */
enum IAPPlatformMallocFlags {
    IAPPlatformMallocFlags_Uncached = 1 << 0,
};

/* iap_platform_get_play_status; stopped, all but state and track_count 0 */
struct IAPPlatformPlayStatus {
    uint32_t track_total_ms;
    uint32_t track_pos_ms;
    uint32_t track_index;
    uint32_t track_count;
    uint32_t track_caps; /* IAPIPodStateTrackCapBits */
    uint8_t  state;      /* IAPIPodStatePlayStatus */
};

/* iap_platform_control */
enum IAPPlatformControl {
    IAPPlatformControl_TogglePlayPause,
    IAPPlatformControl_Play,
    IAPPlatformControl_Pause,
    IAPPlatformControl_Stop,
    IAPPlatformControl_Next,
    IAPPlatformControl_Prev,
    IAPPlatformControl_VolumeUp,
    IAPPlatformControl_VolumeDown,
    IAPPlatformControl_ToggleMute,
    IAPPlatformControl_StartFF,
    IAPPlatformControl_StartRew,
    IAPPlatformControl_EndFFRew,
    /* the chapter where the track has chapters, else the track */
    IAPPlatformControl_NextChapter,
    IAPPlatformControl_PrevChapter,
};

struct IAPPlatformPendingControl {
    uint16_t req_command;
    uint16_t ack_command;
    int32_t  trans_id;
    uint8_t  lingo;
};

/* iap_platform_get_volume */
struct IAPPlatformVolumeStatus {
    uint8_t volume;
    IAPBool muted;
};

/* iap_platform_get_power_status */
struct IAPPlatformPowerStatus {
    uint8_t state; /* IAPIPodStatePowerState */
    uint8_t battery_level;
};

/* iap_platform_get_indexed_track_info */
struct IAPPlatformTrackInfo {
    uint32_t*           total_ms;
    uint32_t*           caps;          /* IAPIPodStateTrackCapBits */
    uint16_t*           chapter_count; /* the playing track's only */
    struct IAPDateTime* release_date;  /* all 0 for none */
    struct IAPSpan*     artist;
    struct IAPSpan*     composer;
    struct IAPSpan*     album;
    struct IAPSpan*     title;
    struct IAPSpan*     genre;
};

/* iap_platform_get_chapter */
struct IAPPlatformChapter {
    uint32_t        index;
    uint32_t        count;
    uint32_t        offset_ms;
    uint32_t        length_ms;
    uint32_t        elapsed_ms;
    struct IAPSpan* name; /* user, may be NULL */
};

/* iap_platform_open_artwork */
struct IAPPlatformArtwork {
    uint16_t  width;  /* user */
    uint16_t  height; /* user */
    IAPBool   color;  /* user */
    IAPBool   valid;  /* library */
    uintptr_t opaque; /* user */
};

/* library routines */
void* iap_platform_malloc(struct IAPContext* iap_ctx, size_t size, int flags);
void  iap_platform_free(struct IAPContext* iap_ctx, void* ptr);
int   iap_platform_send_hid_report(struct IAPContext* iap_ctx, const void* ptr, size_t size);
void  iap_platform_get_random(struct IAPContext* iap_ctx, void* ptr, size_t size);

/* system info */
IAPBool iap_platform_get_ipod_serial_num(struct IAPContext* iap_ctx, struct IAPSpan* serial);
IAPBool iap_platform_get_ipod_name(struct IAPContext* iap_ctx, struct IAPSpan* name);
/* ReturniPodModelNum's payload: the model ID, big-endian, then its string */
IAPBool iap_platform_get_ipod_model_num(struct IAPContext* iap_ctx, struct IAPSpan* model);

/* audio controls */
uint32_t iap_platform_get_time_ms(struct IAPContext* iap_ctx);
IAPBool iap_platform_get_play_status(struct IAPContext* iap_ctx, struct IAPPlatformPlayStatus* status);
void    iap_platform_control(struct IAPContext* iap_ctx, enum IAPPlatformControl control, struct IAPPlatformPendingControl pending);
IAPBool iap_platform_get_volume(struct IAPContext* iap_ctx, struct IAPPlatformVolumeStatus* status);
IAPBool iap_platform_get_power_status(struct IAPContext* iap_ctx, struct IAPPlatformPowerStatus* status);
IAPBool iap_platform_get_shuffle_setting(struct IAPContext* iap_ctx, uint8_t* status /* IAPIPodStateShuffleSettingState */);
/* restore_on_exit: the accessory wants the previous setting back when it detaches */
IAPBool iap_platform_set_shuffle_setting(struct IAPContext* iap_ctx, uint8_t status /* IAPIPodStateShuffleSettingState */, IAPBool restore_on_exit);
IAPBool iap_platform_get_repeat_setting(struct IAPContext* iap_ctx, uint8_t* status /* IAPIPodStateRepeatSettingState */);
IAPBool iap_platform_set_repeat_setting(struct IAPContext* iap_ctx, uint8_t status /* IAPIPodStateRepeatSettingState */, IAPBool restore_on_exit);
IAPBool iap_platform_get_date_time(struct IAPContext* iap_ctx, struct IAPDateTime* time);
IAPBool iap_platform_get_backlight_level(struct IAPContext* iap_ctx, uint8_t* level);
IAPBool iap_platform_get_hold_switch_state(struct IAPContext* iap_ctx, IAPBool* state);
IAPBool iap_platform_get_lineout_usage(struct IAPContext* iap_ctx, IAPBool* used);
/* the audiobook speed, an IAPIPodStateAudiobookSpeeed */
uint8_t iap_platform_get_audiobook_speed(struct IAPContext* iap_ctx);
/* the track position, while playing */
IAPBool iap_platform_set_position(struct IAPContext* iap_ctx, uint32_t pos_ms);
/* volume as IAPPlatformVolumeStatus's; muted, the volume is ignored */
void    iap_platform_set_volume(struct IAPContext* iap_ctx, uint8_t volume, IAPBool muted);
uint32_t iap_platform_get_track_count(struct IAPContext* iap_ctx);
/* the disk's size and free space, in bytes */
IAPBool iap_platform_get_storage_space(struct IAPContext* iap_ctx, uint64_t* total, uint64_t* avail);
IAPBool iap_platform_get_indexed_track_info(struct IAPContext* iap_ctx, uint32_t index, struct IAPPlatformTrackInfo* info);
/* stopped, playback starts there */
IAPBool iap_platform_set_playing_track(struct IAPContext* iap_ctx, uint32_t index);
/* whether open_artwork would find the track's art; never reads the disk for the playing track */
IAPBool iap_platform_track_has_art(struct IAPContext* iap_ctx, uint32_t index);
IAPBool iap_platform_open_artwork(struct IAPContext* iap_ctx, uint32_t index, struct IAPPlatformArtwork* artwork);
IAPBool iap_platform_get_artwork_ptr(struct IAPContext* iap_ctx, struct IAPPlatformArtwork* artwork, struct IAPSpan* span);
IAPBool iap_platform_close_artwork(struct IAPContext* iap_ctx, struct IAPPlatformArtwork* artwork);
/* false for a category the platform does not offer */
IAPBool iap_platform_get_db_count(struct IAPContext* iap_ctx, uint8_t type /* IAPDatabaseType */, uint32_t* count);
IAPBool iap_platform_get_db_record(struct IAPContext* iap_ctx, uint8_t type /* IAPDatabaseType */, uint32_t index, struct IAPSpan* name);
/* an index of 0xFFFFFFFF steps back up a level; sort is SelectSortDBRecord's, 0xFF for none */
IAPBool iap_platform_select_db_record(struct IAPContext* iap_ctx, uint8_t type /* IAPDatabaseType */, uint32_t index, uint8_t sort);
void    iap_platform_reset_db_selection(struct IAPContext* iap_ctx);
/* true when the platform answers the selection itself, with pending, once
 * the library has the Queue it chose */
IAPBool iap_platform_hold_selection(struct IAPContext* iap_ctx, struct IAPPlatformPendingControl pending);
/* the playing track's chapter at index, or its current one for 0xFFFFFFFF;
 * false with no such chapter */
IAPBool iap_platform_get_chapter(struct IAPContext* iap_ctx, uint32_t index, struct IAPPlatformChapter* chapter);
IAPBool iap_platform_set_chapter(struct IAPContext* iap_ctx, uint32_t index);
/* a track's chapter at index; only the playing track's are known */
IAPBool iap_platform_get_track_chapter(struct IAPContext* iap_ctx, uint32_t track, uint32_t index, struct IAPPlatformChapter* chapter);

/* other callbacks */
IAPBool iap_platform_on_acc_samprs_received(struct IAPContext* iap_ctx, struct IAPSpan* samprs);
void    iap_platform_on_audio_attrs_ack(struct IAPContext* iap_ctx, IAPBool success);
/* RetAccessoryInfo's payload, whole, before it is read */
void    iap_platform_on_acc_info(struct IAPContext* iap_ctx, const struct IAPSpan* info);

/* debugging */
void iap_platform_dump_hex(const void* ptr, size_t size);

#ifdef __cplusplus
}
#endif

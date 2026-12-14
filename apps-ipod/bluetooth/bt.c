/***************************************************************************
 * Original code from BlackIsBlack/rockbox-h2-bluetooth
 * was: apps/bluetooth/bt.c
 * Copyright (C) 2026 Cameron, Skye Green
 * GNU General Public License (version 2+)
 *
 * Bluetooth on the HiFi Walker H2: the radio on and off, finding, pairing
 * and connecting headphones and speakers, the A2DP stream through the
 * Bluetooth PCM sink, AVRCP both ways, the HFP link that brings the
 * headphones' battery, the device list and the Bluetooth log.
 ****************************************************************************/

#define LOGF_ENABLE
/* Bluedroid's headers test settings this port leaves undefined, which
 * read as 0 as they mean to */
#pragma GCC diagnostic ignored "-Wundef"
#include "input/action.h"
#include "asm/thread.h"
#include "bluetooth/codecs.h"
#include "bt_hci.h"
#include "btc_av.h"
#include "button.h"
#include "esp_a2dp_api.h"
#include "esp_avrc_api.h"
#include "esp_bt_defs.h"
#include "esp_bt_device.h"
#include "esp_bt_main.h"
#include "esp_gap_bt_api.h"
#include "esp_hf_ag_api.h"
#include "bluetooth/hfp_at.h"
#include "powermgmt.h"
#include "widgets/list.h"
#include "logf.h"
#include "panic.h"
#include "pcm-internal.h"
#include "pcm.h"
#include "pcm_sink.h"
#include "pcm_mixer.h"
#include "pcm_sw_volume.h"
#include "queue.h"
#include "semaphore.h"
#include "widgets/splash.h"
#include "stack/a2d_api.h"
#include "stack/a2d_sbc.h"
#include "system.h"
#include "thread.h"
#include "tick.h"
#include "tlsf.h"
#include "system/strutil.h"   /* open_utf8, read_line */
#include "system/volume.h"    /* setvol */
#include "sound.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <stdarg.h>
#include "mutex.h"
#include "audio.h"
#include "system/appevents.h"
#include "playlist/playlist.h"
#include "rb_avrc.h"
#include "lang.h"
#include "settings/settings.h"
#include "widgets/yesno.h"
#include "widgets/keyboard.h"
#include "strlcpy.h"
#include "system/debug_log.h"

/* The Bluetooth Log, bluetooth.log in .rockbox/logs, rotated and switched
 * off with the other debug logs. Bluedroid's errors and warnings land here
 * too (esp_log.h). Each line is written through: slow, but the line before
 * a hang is the one wanted. */
static struct mutex bt_log_mutex;

void bt_log(const char *fmt, ...)
{
    if (!debug_log_enabled(DEBUG_LOG_BLUETOOTH))
        return;
    /* static: Bluedroid threads that log only have ~3 KiB of stack */
    static char buf[256];
    mutex_lock(&bt_log_mutex);
    int n = snprintf(buf, sizeof(buf), "%ld.%02ld ",
                     current_tick / HZ, current_tick % HZ);
    va_list ap;
    va_start(ap, fmt);
    n += vsnprintf(buf + n, sizeof(buf) - n, fmt, ap);
    va_end(ap);
    if (n >= (int)sizeof(buf) - 1)
        n = sizeof(buf) - 2;
    if (n > 0 && buf[n - 1] != '\n')
        buf[n++] = '\n';

    int fd = debug_log_open(DEBUG_LOG_BLUETOOTH);
    if (fd >= 0) {
        write(fd, buf, n);
        debug_log_close(DEBUG_LOG_BLUETOOTH, fd);
    }
    mutex_unlock(&bt_log_mutex);
}

#undef logf
#define logf bt_log

/* Shown as the device list title; set from BT threads, drawn by the UI */
static char bt_status[64];
static volatile bool bt_status_changed;
static volatile bool bt_status_popup;

static void bt_set_status(bool popup, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(bt_status, sizeof(bt_status), fmt, ap);
    va_end(ap);
    bt_log("status: %s", bt_status);
    bt_status_popup = popup;
    bt_status_changed = true;
    button_queue_post(BUTTON_REDRAW, 0);
}

#define BT_MAX_NAME_LEN 64
#define BT_MAX_ENTRIES 64

typedef struct {
    bool valid;
    bool paired;
    bool here;      /* found by a scan, or answered a page, since the list
                       opened: there to connect to */
    esp_bd_addr_t addr;
    int8_t rssi;
    char name[BT_MAX_NAME_LEN];
} bt_list_entry_t;

static bt_list_entry_t bt_entries[BT_MAX_ENTRIES + 1];
/* The probe of paired devices, bt_probe_paired() */
static volatile bool bt_list_open;
static int bt_probe_next = BT_MAX_ENTRIES;
static int bt_probing = -1;

static struct a2dp_codec *current_codec = NULL;
static esp_a2d_audio_state_t bt_current_state = ESP_A2D_AUDIO_STATE_SUSPEND;

static esp_bd_addr_t bt_target_addr;   /* device we last tried to connect */
static char bt_target_name[BT_MAX_NAME_LEN];
static bool bt_connected;
static int bt_batt_pct = -1; /* connected headphones' battery, -1 = unknown */
static int bt_connect_tries;   /* connect attempts left to make, see DISCONNECTED */
/* bt_target_addr is who we're connecting to, this is who we're connected
 * to (valid while bt_connected). They differ while switching devices. */
static esp_bd_addr_t bt_conn_addr;
static bool bt_switching;            /* connect to bt_target_addr once the old one is gone */
static bool bt_resume_after_switch;  /* it was playing when the switch started */

/* Pairing that needs the user (car stereos and the like). The GAP callback
 * fills this in, the device list (UI thread) asks and answers. */
enum { BT_PAIR_NONE, BT_PAIR_CONFIRM, BT_PAIR_SHOW_CODE, BT_PAIR_PIN };
static volatile int bt_pair_req;
static esp_bd_addr_t bt_pair_bda;
static uint32_t bt_pair_code;

/* the config the stack opened the stream with (ESP_A2D_AUDIO_CFG_EVT) */
static esp_a2d_mcc_t bt_open_cfg;
static bool bt_open_cfg_valid;
static volatile long bt_idle_since; /* for Auto Off When Idle */
static volatile bool bt_abs_vol;     /* headphones control the volume */
static volatile int bt_abs_vol_sent = -1; /* last 0..127 value exchanged */

const char *bt_codec_name(void)
{
    if (current_codec == &a2dp_codec_ldac)    return "LDAC";
    if (current_codec == &a2dp_codec_aptx_hd) return "aptX HD";
    if (current_codec == &a2dp_codec_aptx)    return "aptX";
    if (current_codec == &a2dp_codec_sbc)     return "SBC";
    return "?";
}

#define NUM_CODECS 4

static struct a2dp_codec *codec_list[NUM_CODECS] = {
    &a2dp_codec_ldac,
    &a2dp_codec_aptx_hd,
    &a2dp_codec_aptx,
    &a2dp_codec_sbc,
};

static void bt_app_gap_cb(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param);
static void bt_app_a2d_cb(esp_a2d_cb_event_t event, esp_a2d_cb_param_t *param);
static void bt_app_avrc_tg_cb(esp_avrc_tg_cb_event_t event, esp_avrc_tg_cb_param_t *param);

static struct mutex bt_power_mutex; /* UI vs. startup thread */
static bool bt_avrc_play_status_registered;
static volatile bool bt_avrc_track_registered;
static void bt_track_changed(unsigned short id, void *data);

#define BT_LAST_FILE ROCKBOX_DIR "/bt_last.dat"

/* Losing the headphones pauses playback, like a wired unplug. Called
 * before audio is switched back to the DAC so nothing leaks out there. */
bool bt_is_enabled(void)
{
    return esp_bluedroid_get_status() == ESP_BLUEDROID_STATUS_ENABLED;
}

static bool bt_lookup_name(const esp_bd_addr_t addr, char *name, size_t size)
{
    size_t len = size - 1;
    if (esp_bt_gap_get_bond_device_property((uint8_t *)addr, "RbDeviceName", name, &len) != ESP_OK)
        return false;
    name[len] = 0;
    return true;
}

static void bt_save_last(const esp_bd_addr_t addr)
{
    int fd = open(BT_LAST_FILE, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd >= 0) {
        write(fd, addr, ESP_BD_ADDR_LEN);
        close(fd);
    }
}

/* Reconnect to the device we were last connected to, if still paired */
static void bt_connect_last(void)
{
    esp_bd_addr_t addr;
    int fd = open(BT_LAST_FILE, O_RDONLY);
    if (fd < 0)
        return;
    bool ok = read(fd, addr, ESP_BD_ADDR_LEN) == ESP_BD_ADDR_LEN;
    close(fd);
    if (!ok || !bt_lookup_name(addr, bt_target_name, sizeof(bt_target_name)))
        return;
    memcpy(bt_target_addr, addr, ESP_BD_ADDR_LEN);
    bt_log("reconnect " ESP_BD_ADDR_STR " '%s'", ESP_BD_ADDR_HEX(addr), bt_target_name);
    bt_connect_tries = 1;
    if (esp_a2d_source_connect(addr) == ESP_OK)
        bt_set_status(false, str(LANG_BLUETOOTH_CONNECTING), bt_target_name);
}

/* HFP AG: we only want the headphones' battery (see hfp_at.c). Answer
 * what an AG must answer and report "no calls", nothing more. */
static void bt_app_hf_cb(esp_hf_cb_event_t event, esp_hf_cb_param_t *param)
{
    switch (event) {
        case ESP_HF_CONNECTION_STATE_EVT:
            logf("hf conn state %d", param->conn_stat.state);
            if (param->conn_stat.state == ESP_HF_CONNECTION_STATE_DISCONNECTED)
                bt_batt_pct = -1;
            break;
        case ESP_HF_CIND_RESPONSE_EVT: {
            int lvl = battery_level(); /* our own battery, 0-5 for +CIND */
            esp_hf_ag_cind_response(param->cind_rep.remote_addr,
                                    ESP_HF_CALL_STATUS_NO_CALLS,
                                    ESP_HF_CALL_SETUP_STATUS_IDLE,
                                    ESP_HF_NETWORK_STATE_NOT_AVAILABLE, 0,
                                    ESP_HF_ROAMING_STATUS_INACTIVE,
                                    lvl < 0 ? 5 : lvl / 20,
                                    ESP_HF_CALL_HELD_STATUS_NONE);
            break;
        }
        case ESP_HF_COPS_RESPONSE_EVT:
            esp_hf_ag_cops_response(param->cops_rep.remote_addr, "PodBox");
            break;
        case ESP_HF_DIAL_EVT: /* no phone here */
            esp_hf_ag_cmee_send(param->out_call.remote_addr, ESP_HF_AT_RESPONSE_CODE_ERR,
                                ESP_HF_CME_OPERATION_NOT_SUPPORTED);
            break;
        case ESP_HF_UNAT_RESPONSE_EVT: {
            const char *reply;
            bool ok;
            int pct = hfp_at_handle(param->unat_rep.unat, &reply, &ok);
            logf("hf AT%s -> %s%s", param->unat_rep.unat, reply ? reply : "", ok ? " OK" : "ERROR");
            if (pct >= 0 && pct != bt_batt_pct) {
                char val[8];
                bt_batt_pct = pct;
                snprintf(val, sizeof(val), "%d", pct); /* "last seen" in Devices */
                esp_bt_gap_set_bond_device_property(param->unat_rep.remote_addr, "RbBattery",
                                                    val, strlen(val));
                button_queue_post(BUTTON_REDRAW, 0); /* refresh Devices list */
            }
            if (!ok) {
                esp_hf_ag_unknown_at_send(param->unat_rep.remote_addr, NULL); /* ERROR */
                break;
            }
            if (reply)
                esp_hf_ag_unknown_at_send(param->unat_rep.remote_addr, (char *)reply);
            esp_hf_ag_cmee_send(param->unat_rep.remote_addr, ESP_HF_AT_RESPONSE_CODE_OK,
                                ESP_HF_CME_AG_FAILURE);
            break;
        }
        default:
            logf("hf %d", event);
            break;
    }
}

static void bt_app_avrc_ct_cb(esp_avrc_ct_cb_event_t event, esp_avrc_ct_cb_param_t *param);

/* Bring the stack up. If any step fails, tear it all down again, show a
 * message (unless quiet) and return false. Never panics. */
static bool bt_enable(bool quiet)
{
    esp_err_t ret = ESP_OK;
    const char *what = NULL;
#define BT_TRY(call, step) do { if ((ret = (call)) != ESP_OK) { what = (step); goto fail; } } while (0)

    mutex_lock(&bt_power_mutex);
    if (esp_bluedroid_get_status() == ESP_BLUEDROID_STATUS_ENABLED) {
        mutex_unlock(&bt_power_mutex);
        return true;
    }
    if (!quiet)
        splash(0, str(LANG_BLUETOOTH_STARTING));
    bt_log("--- enabling bluetooth ---");
    bt_idle_since = current_tick;
    if (!bt_hci_enable(debug_log_enabled(DEBUG_LOG_BLUETOOTH))) {
        ret = ESP_FAIL;
        what = bt_hci_failed_step();
        if (!what)
            what = "controller";
        goto fail;
    }
    esp_bluedroid_config_t cfg = BT_BLUEDROID_INIT_CONFIG_DEFAULT();
    cfg.sc_en = true;
    BT_TRY(esp_bluedroid_init_with_cfg(&cfg), "stack init");
    BT_TRY(esp_bluedroid_enable(), "stack enable");
    esp_bt_io_cap_t iocap = ESP_BT_IO_CAP_IO;
    BT_TRY(esp_bt_gap_set_security_param(ESP_BT_SP_IOCAP_MODE, &iocap, sizeof(uint8_t)), "security");
    esp_bt_pin_code_t pin_code;
    esp_bt_gap_set_pin(ESP_BT_PIN_TYPE_VARIABLE, 0, pin_code);
    BT_TRY(esp_bt_gap_register_callback(bt_app_gap_cb), "gap");
    char device_name[32] = "PodBox";
    int fd = open_utf8(ROCKBOX_DIR "/playername.txt", O_RDONLY);
    if (fd >= 0) {
        read_line(fd, device_name, sizeof(device_name));
        close(fd);
        device_name[sizeof(device_name)-1] = 0;
    }
    BT_TRY(esp_bt_gap_set_device_name(device_name), "device name");
    BT_TRY(esp_avrc_tg_init(), "avrcp tg");
    BT_TRY(esp_avrc_tg_register_callback(bt_app_avrc_tg_cb), "avrcp tg");

    esp_avrc_psth_bit_mask_t psth = {0};
    esp_avrc_psth_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_SET, &psth, ESP_AVRC_PT_CMD_PLAY);
    esp_avrc_psth_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_SET, &psth, ESP_AVRC_PT_CMD_PAUSE);
    esp_avrc_psth_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_SET, &psth, ESP_AVRC_PT_CMD_STOP);
    esp_avrc_psth_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_SET, &psth, ESP_AVRC_PT_CMD_FORWARD);
    esp_avrc_psth_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_SET, &psth, ESP_AVRC_PT_CMD_BACKWARD);
    esp_avrc_psth_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_SET, &psth, ESP_AVRC_PT_CMD_FAST_FORWARD);
    esp_avrc_psth_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_SET, &psth, ESP_AVRC_PT_CMD_REWIND);
    BT_TRY(esp_avrc_tg_set_psth_cmd_filter(ESP_AVRC_PSTH_FILTER_SUPPORTED_CMD, &psth), "avrcp tg");

    /* the rest is nice to have: log, never fail */
    /* Headphones need our play status for in-ear detection */
    esp_avrc_rn_evt_cap_mask_t evt_set = {0};
    esp_avrc_rn_evt_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_SET, &evt_set,
                                        ESP_AVRC_RN_PLAY_STATUS_CHANGE);
    esp_avrc_rn_evt_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_SET, &evt_set,
                                        ESP_AVRC_RN_TRACK_CHANGE);
    if ((ret = esp_avrc_tg_set_rn_evt_cap(&evt_set)) != ESP_OK)
        bt_log("avrcp: play status notifications unavailable (%d)", ret);
    /* controller role: absolute volume */
    if ((ret = esp_avrc_ct_init()) != ESP_OK
        || (ret = esp_avrc_ct_register_callback(bt_app_avrc_ct_cb)) != ESP_OK)
        bt_log("avrcp: volume sync unavailable (%d)", ret);

    BT_TRY(esp_a2d_source_init(), "a2dp");
    BT_TRY(esp_a2d_register_callback(bt_app_a2d_cb), "a2dp");
    esp_a2d_mcc_t mcc;
    mcc.losc = A2D_SBC_INFO_LEN;
    mcc.media_type = A2D_MEDIA_TYPE_AUDIO;
    mcc.codec_type = ESP_A2D_MCT_SBC;
    mcc.cie.sbc_info.samp_freq    = ESP_A2D_SBC_CIE_SF_44K | ESP_A2D_SBC_CIE_SF_48K;
    mcc.cie.sbc_info.ch_mode      = ESP_A2D_SBC_CIE_CH_MODE_JOINT_STEREO;
    mcc.cie.sbc_info.block_len    = ESP_A2D_SBC_CIE_BLOCK_LEN_16;
    mcc.cie.sbc_info.num_subbands = ESP_A2D_SBC_CIE_NUM_SUBBANDS_8;
    mcc.cie.sbc_info.alloc_mthd   = ESP_A2D_SBC_CIE_ALLOC_MTHD_LOUDNESS;
    mcc.cie.sbc_info.min_bitpool  = 3;
    mcc.cie.sbc_info.max_bitpool  = 53;
    BT_TRY(esp_a2d_source_register_stream_endpoint(0, &mcc), "a2dp endpoint");
    if ((ret = esp_hf_ag_register_callback(bt_app_hf_cb)) != ESP_OK
        || (ret = esp_hf_ag_init()) != ESP_OK)
        bt_log("hfp: headphone battery unavailable (%d)", ret);
    BT_TRY(esp_bt_gap_set_scan_mode(ESP_BT_CONNECTABLE, ESP_BT_NON_DISCOVERABLE), "scan mode");

    esp_bd_addr_t bonded_addrs[BT_MAX_ENTRIES];
    int num_bonded_addrs = BT_MAX_ENTRIES;
    esp_bt_gap_get_bond_device_list(&num_bonded_addrs, bonded_addrs);
    for (int i = 0; i < num_bonded_addrs; i++) {
        memcpy(bt_entries[i].addr, (bonded_addrs + i), ESP_BD_ADDR_LEN);
        if (!bt_lookup_name(bt_entries[i].addr, bt_entries[i].name, BT_MAX_NAME_LEN))
            strlcpy(bt_entries[i].name, str(LANG_BLUETOOTH_UNKNOWN_DEVICE), BT_MAX_NAME_LEN);
        bt_entries[i].rssi = -128;
        bt_entries[i].paired = true;
        bt_entries[i].here = false;
        bt_entries[i].valid = true;
    }
    bt_entries[num_bonded_addrs].valid = false;
    global_settings.bt_power = true;
    mutex_unlock(&bt_power_mutex);
    return true;

fail:
#undef BT_TRY
    bt_log("bluetooth failed to start: %s (%d)", what, ret);
    /* each of these is a no-op if that part never came up */
    esp_hf_ag_deinit();
    esp_a2d_source_deinit();
    esp_avrc_ct_deinit();
    esp_avrc_tg_deinit();
    esp_bluedroid_disable();
    esp_bluedroid_deinit();
    bt_hci_disable();
    global_settings.bt_power = false;
    mutex_unlock(&bt_power_mutex);
    if (!quiet)
        splashf(HZ * 3, str(LANG_BLUETOOTH_START_FAILED), what, ret);
    return false;
}

/* From Bluetooth back to the player's own output, and nothing when
 * another output (a car, a dock) has the sound. The shared software volume
 * comes back first: while the headphones set the volume it sits at full
 * scale, and the wired output would play its first buffer so. */
static void bt_to_builtin(bool quiet)
{
    if (pcm_current_sink() != PCM_SINK_BLUETOOTH)
        return;
    bt_abs_vol = false;
    setvol();
    if (quiet)
        mixer_switch_sink_quiet(PCM_SINK_BUILTIN);
    else
        mixer_switch_sink(PCM_SINK_BUILTIN);
    setvol();
}

void bt_disable(void)
{
    mutex_lock(&bt_power_mutex);
    if (bt_is_enabled()) {
        /* Back to the player's own output first: Pause on Unplug acts on
         * the going, as it does for any output */
        bt_to_builtin(false);
        /* no AVRCP notifications once the stack is going away */
        bt_avrc_play_status_registered = false;
        bt_avrc_track_registered = false;
        /* stop the codec thread before tearing the stack down */
        bt_current_state = ESP_A2D_AUDIO_STATE_SUSPEND;
        sleep(HZ / 10);
        esp_bt_gap_cancel_discovery();
        esp_a2d_source_deinit();
        esp_avrc_tg_deinit();
        esp_avrc_ct_deinit();
        esp_hf_ag_deinit();
        esp_bluedroid_disable();
        esp_bluedroid_deinit();
        bt_hci_disable();
        if (current_codec != NULL) {
            current_codec->deinit();
            current_codec = NULL;
        }
        bt_to_builtin(true);
        bt_log("--- bluetooth off ---");
    }
    global_settings.bt_power = false;
    bt_connected = false;
    bt_switching = false;
    bt_resume_after_switch = false;
    bt_batt_pct = -1;
    bt_abs_vol = false;
    bt_abs_vol_sent = -1;
    bt_avrc_play_status_registered = false;
    strlcpy(bt_status, str(LANG_BLUETOOTH_DEVICES), sizeof(bt_status));
    mutex_unlock(&bt_power_mutex);
}

/* Setting "Bluetooth" (Bluetooth Settings, Quick Screen, Shortcuts).
 * Turning it on also reconnects the last headphones. */
/* Set once bt_init() has made the heap and the locks */
static bool bt_ready;

void bt_power_setting_changed(bool on)
{
    /* Loading the settings at boot calls this before bt_init(); then only
     * Enable on Startup starts Bluetooth */
    if (!bt_ready)
        return;
    if (on && !bt_is_enabled()) {
        if (bt_enable(false))
            bt_connect_last();
    } else if (!on && bt_is_enabled()) {
        bt_disable();
    }
}

static bool bluetooth_enable_discover(void)
{
    esp_err_t ret;
    if (!bt_enable(false))
        return false;
    if ((ret = esp_bt_gap_start_discovery(ESP_BT_INQ_MODE_GENERAL_INQUIRY, 5, 0)) != ESP_OK) {
        bt_set_status(true, str(LANG_BLUETOOTH_SEARCH_FAILED), ret);
    }
    return true;
}

/* Background manager: "Enable on Startup" (firmware upload takes a moment,
 * keep it off the boot path) and "Auto Off When Idle". */
static uint32_t bt_mgr_stack[(16 * 1024) / sizeof(uint32_t)];

static void bt_mgr_task(void)
{
    if (global_settings.bt_on_startup && bt_enable(true))
        bt_connect_last();
    while (true) {
        sleep(HZ * 5);
        if (!bt_is_enabled() || bt_connected || global_settings.bt_auto_off == 0) {
            bt_idle_since = current_tick;
            continue;
        }
        if (TIME_AFTER(current_tick, bt_idle_since + global_settings.bt_auto_off * 60 * HZ)) {
            bt_log("auto off: no connection for %d min", global_settings.bt_auto_off);
            bt_disable();
        }
    }
}

extern unsigned char btbuf[];

void bt_init(void)
{
    /* Bluedroid's own heap, between the audio and codec buffers (app.lds) */
    memset(btbuf, 0, 4); /* so TLSF finds no pool left from before */
    init_memory_pool(BT_HEAP_SIZE, btbuf);
    global_settings.bt_power = false; /* the saved value means nothing at boot */
    strlcpy(bt_status, str(LANG_BLUETOOTH_DEVICES), sizeof(bt_status));
    mutex_init(&bt_log_mutex);
    mutex_init(&bt_power_mutex);
    add_event(PLAYBACK_EVENT_TRACK_CHANGE, bt_track_changed);
    bt_ready = true;
    create_thread(bt_mgr_task, bt_mgr_stack, sizeof(bt_mgr_stack), 0,
                  "bt_mgr" IF_PRIO(, PRIORITY_BACKGROUND));
}

static volatile bool bt_discovering;

static void bt_disconnect_device(esp_bd_addr_t addr)
{
    esp_hf_ag_slc_disconnect(addr); /* battery link, else the ACL stays up */
    esp_a2d_source_disconnect(addr);
}

static void bt_pair_request(int type, const esp_bd_addr_t bda, uint32_t code)
{
    memcpy(bt_pair_bda, bda, ESP_BD_ADDR_LEN);
    bt_pair_code = code;
    bt_pair_req = type;
    button_queue_post(BUTTON_REDRAW, 0); /* wake the device list */
}

/* UI thread: answer a pairing request from the device list */
static void bt_handle_pairing(void)
{
    char msg[96];
    esp_bd_addr_t bda;
    int req = bt_pair_req;
    unsigned long code = bt_pair_code;
    const char *name = bt_target_name[0] ? bt_target_name
                                          : (const char *)str(LANG_BLUETOOTH_OTHER_DEVICE);

    memcpy(bda, bt_pair_bda, ESP_BD_ADDR_LEN);
    switch (req) {
        case BT_PAIR_CONFIRM:
            bt_pair_req = BT_PAIR_NONE;
            snprintf(msg, sizeof(msg), str(LANG_BLUETOOTH_CONFIRM_CODE), name, code);
            esp_bt_gap_ssp_confirm_reply(bda, yesno_pop(msg));
            break;
        case BT_PAIR_SHOW_CODE: {
            /* stays up until pairing finishes (or gives up after 30 s) */
            long until = current_tick + 30 * HZ;
            snprintf(msg, sizeof(msg), str(LANG_BLUETOOTH_TYPE_CODE), code, name);
            while (bt_pair_req == BT_PAIR_SHOW_CODE && TIME_BEFORE(current_tick, until))
                splash(HZ / 2, msg);
            if (bt_pair_req == BT_PAIR_SHOW_CODE)
                bt_pair_req = BT_PAIR_NONE;
            break;
        }
        case BT_PAIR_PIN: {
            char pin[17] = "0000";
            esp_bt_pin_code_t pin_code = {0};
            bt_pair_req = BT_PAIR_NONE;
            char title[64];
            snprintf(title, sizeof(title), str(LANG_BLUETOOTH_ENTER_PIN), name);
            bool ok = dialog_input(title, pin, sizeof(pin)) == 0 && pin[0] != 0;
            size_t len = ok ? strlen(pin) : 0;
            memcpy(pin_code, pin, len);
            esp_bt_gap_pin_reply(bda, ok, len, pin_code);
            break;
        }
    }
}

/* Devices list: row 0 scans, then one row per device. A paired device is
 * an on/off row, on while connected, so a theme draws it as a switch. */
static int bt_entry_count(void)
{
    int size = 0;
    while (size < BT_MAX_ENTRIES && bt_entries[size].valid)
        size++;
    return size;
}

static bt_list_entry_t *bt_entry_for_row(int selected_item)
{
    int i = selected_item - 1;
    return (i >= 0 && i < bt_entry_count()) ? &bt_entries[i] : NULL;
}

int bt_action_callback(int action, struct gui_synclist *lists)
{
    if (bt_pair_req != BT_PAIR_NONE) {
        bt_handle_pairing();
        action = ACTION_REDRAW;
    }
    switch (action) {
        case ACTION_REDRAW: {
            if (bt_status_changed) {
                bt_status_changed = false;
                gui_synclist_set_title(lists, bt_status, Icon_NOICON);
                if (bt_status_popup) {
                    bt_status_popup = false;
                    splash(HZ * 2, bt_status);
                }
            }
            gui_synclist_set_nb_items(lists, bt_entry_count() + 1);
            return ACTION_REDRAW;
        }
        case ACTION_STD_OK: {
            bt_list_entry_t *entry = bt_entry_for_row(lists->selected_item);
            if (!entry) { /* Find Nearby Devices */
                esp_err_t ret = ESP_OK;
                bt_idle_since = current_tick;
                if (!bt_discovering)
                    ret = esp_bt_gap_start_discovery(ESP_BT_INQ_MODE_GENERAL_INQUIRY, 5, 0);
                if (ret != ESP_OK)
                    bt_set_status(true, str(LANG_BLUETOOTH_SEARCH_FAILED), ret);
                return ACTION_REDRAW;
            }
            esp_err_t ret;
            if (bt_connected && memcmp(entry->addr, bt_conn_addr, ESP_BD_ADDR_LEN) == 0) {
                /* its switch is on: turn it off */
                bt_switching = false;
                bt_disconnect_device(entry->addr);
                bt_set_status(false, "%s", str(LANG_BLUETOOTH_DISCONNECTING));
                return ACTION_NONE;
            }
            /* paging while an inquiry runs is unreliable; ESP-IDF's own
             * A2DP source example stops discovery first too */
            bt_probe_next = BT_MAX_ENTRIES;
            esp_bt_gap_cancel_discovery();
            memcpy(bt_target_addr, entry->addr, ESP_BD_ADDR_LEN);
            strlcpy(bt_target_name, entry->name, sizeof(bt_target_name));
            bt_log("connect " ESP_BD_ADDR_STR " '%s'", ESP_BD_ADDR_HEX(entry->addr), entry->name);
            bt_connect_tries = 1;
            if (bt_connected) {
                /* We can only stream to one device. Hang up the current
                 * one, the new one gets connected on DISCONNECTED. */
                int st = audio_status();
                bt_resume_after_switch = (st & AUDIO_STATUS_PLAY) && !(st & AUDIO_STATUS_PAUSE);
                bt_switching = true;
                bt_disconnect_device(bt_conn_addr);
                bt_set_status(false, str(LANG_BLUETOOTH_SWITCHING), entry->name);
                return ACTION_NONE;
            }
            if ((ret = esp_a2d_source_connect(entry->addr)) != ESP_OK) {
                bt_set_status(true, str(LANG_BLUETOOTH_CONNECT_FAILED), ret);
                return ACTION_NONE;
            }
            bt_set_status(false, str(LANG_BLUETOOTH_CONNECTING), entry->name);
            return ACTION_NONE;
        }
        case ACTION_STD_CONTEXT: {
            bt_list_entry_t *entry = bt_entry_for_row(lists->selected_item);
            if (!entry)
                return ACTION_NONE;
            if (!bt_connected || memcmp(entry->addr, bt_conn_addr, ESP_BD_ADDR_LEN) != 0) {
                bt_set_status(true, "%s isn't connected", entry->name);
                return ACTION_NONE;
            }
            bt_switching = false;
            bt_disconnect_device(entry->addr);
            bt_set_status(false, "%s", str(LANG_BLUETOOTH_DISCONNECTING));
            return ACTION_NONE;
        }
        case ACTION_STD_MENU:
            bt_disable();
            return ACTION_STD_CANCEL;
        default:
            return action;
    }
}

static bool bt_entry_connected(const bt_list_entry_t *entry)
{
    return bt_connected
        && memcmp(entry->addr, bt_conn_addr, ESP_BD_ADDR_LEN) == 0;
}

const char * bt_getname(int selected_item, void * data, char * buffer, size_t buffer_len)
{
    (void)data;
    bt_list_entry_t *entry = bt_entry_for_row(selected_item);
    if (!entry) /* row 0 */
        return str(bt_discovering ? LANG_BLUETOOTH_SEARCHING : LANG_BLUETOOTH_FIND);

    if (!bt_entry_connected(entry))
        return entry->name;
    if (bt_batt_pct >= 0)
        snprintf(buffer, buffer_len, "%s (%s, %d%%)",
                 entry->name, bt_codec_name(), bt_batt_pct);
    else
        snprintf(buffer, buffer_len, "%s (%s)", entry->name, bt_codec_name());
    return buffer;
}

/* A paired device there to connect to, or connected: a switch */
static bool bt_entry_switch(const bt_list_entry_t *entry)
{
    return entry && entry->paired
        && (entry->here || bt_entry_connected(entry));
}

static enum list_row_kind bt_get_kind(int selected_item, void *data)
{
    (void)data;
    return bt_entry_switch(bt_entry_for_row(selected_item))
           ? LIST_ROW_TOGGLE : LIST_ROW_ACTION;
}

static const char *bt_get_value(int selected_item, void *data,
                                char *buffer, size_t buffer_len)
{
    (void)data; (void)buffer; (void)buffer_len;
    bt_list_entry_t *entry = bt_entry_for_row(selected_item);
    if (!bt_entry_switch(entry))
        return NULL;
    return str(bt_entry_connected(entry) ? LANG_SET_BOOL_YES : LANG_SET_BOOL_NO);
}

bool bt_scan(void)
{
    struct simplelist_info info;


    if (!bluetooth_enable_discover())
        return false;
    bt_idle_since = current_tick; /* don't auto-off while picking a device */

    /* Which paired devices are there is found again each time: the scan
     * started above, then a page of each */
    for (int i = 0; i < BT_MAX_ENTRIES && bt_entries[i].valid; i++)
        bt_entries[i].here = false;
    bt_probe_next = BT_MAX_ENTRIES;
    bt_list_open = true;

    bt_status_changed = false;
    simplelist_info_init(&info, bt_status, bt_entry_count() + 1, NULL); /* items, not lines */
    info.scroll_all = false;
    info.action_callback = bt_action_callback;
    info.get_name = bt_getname;
    info.get_kind = bt_get_kind;
    info.get_value = bt_get_value;
    bool ret = simplelist_show_list(&info);
    bt_list_open = false;
    return ret;
}

/* Paired devices are only found by a scan in pairing mode; one that is
 * switched on answers a page for its name instead. Run from the GAP
 * callback once a scan ends, one device at a time, while the list is open:
 * paging during a scan is unreliable. */

static void bt_probe_paired(void)
{
    if (!bt_list_open || bt_discovering || bt_probing >= 0)
        return;
    for (; bt_probe_next < BT_MAX_ENTRIES && bt_entries[bt_probe_next].valid;
         bt_probe_next++) {
        bt_list_entry_t *e = &bt_entries[bt_probe_next];
        if (!e->paired || e->here || bt_entry_connected(e))
            continue;
        if (esp_bt_gap_read_remote_name(e->addr) == ESP_OK) {
            bt_probing = bt_probe_next++;
            return;
        }
    }
}

static void process_inquiry_scan_result(esp_bt_gap_cb_param_t *param)
{
    uint32_t cod = 0;     /* class of device */
    uint8_t *eir = NULL;
    esp_bt_gap_dev_prop_t *p;
    int8_t rssi = -127;

    for (int i = 0; i < param->disc_res.num_prop; i++) {
        p = param->disc_res.prop + i;
        switch (p->type) {
        case ESP_BT_GAP_DEV_PROP_COD:
            cod = *(uint32_t *)(p->val);
            break;
        case ESP_BT_GAP_DEV_PROP_EIR:
            eir = (uint8_t *)(p->val);
            break;
        case ESP_BT_GAP_DEV_PROP_RSSI:
            rssi = *(uint8_t *)(p->val);
        default:
            break;
        }
    }

    if (!esp_bt_gap_is_valid_cod(cod) || eir == NULL) {
        return;
    }
    /* only things that can play our audio: audio/video devices, or
     * anything advertising the audio/rendering service */
    if (esp_bt_gap_get_cod_major_dev(cod) != ESP_BT_COD_MAJOR_DEV_AV &&
        !(esp_bt_gap_get_cod_srvc(cod) & (ESP_BT_COD_SRVC_AUDIO | ESP_BT_COD_SRVC_RENDERING))) {
        return;
    }

    uint8_t *rmt_bdname = NULL;
    uint8_t rmt_bdname_len = 0;

    /* get complete or short local name from eir data */
    rmt_bdname = esp_bt_gap_resolve_eir_data(eir, ESP_BT_EIR_TYPE_CMPL_LOCAL_NAME, &rmt_bdname_len);
    if (!rmt_bdname) {
        rmt_bdname = esp_bt_gap_resolve_eir_data(eir, ESP_BT_EIR_TYPE_SHORT_LOCAL_NAME, &rmt_bdname_len);
    }
    if (!rmt_bdname) {
        return; // Don't show nameless devices
    }

    int bdname_len = MIN(rmt_bdname_len, BT_MAX_NAME_LEN - 1);

    int i = 0;
    while (i < BT_MAX_ENTRIES && (bt_entries[i].valid && (memcmp(bt_entries[i].addr, param->disc_res.bda, ESP_BD_ADDR_LEN) != 0))) {
        i++;
    }
    if (i < BT_MAX_ENTRIES) {
        if (!bt_entries[i].valid) {
            bt_entries[i + 1].valid = false; /* new last entry: end the list */
            bt_entries[i].paired = false;
        }
        memcpy(bt_entries[i].addr, param->disc_res.bda, ESP_BD_ADDR_LEN);
        memcpy(bt_entries[i].name, rmt_bdname, bdname_len);
        bt_entries[i].name[bdname_len] = '\0';
        bt_entries[i].rssi = rssi;
        bt_entries[i].here = true;
        bt_entries[i].valid = true;
        button_queue_post(BUTTON_REDRAW, 0);
    }
}

static void bt_app_gap_cb(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param)
{
    switch (event) {
        case ESP_BT_GAP_DISC_RES_EVT:
            logf("gap %d " ESP_BD_ADDR_STR, event, ESP_BD_ADDR_HEX(param->disc_res.bda));
            process_inquiry_scan_result(param);
            return;
        case ESP_BT_GAP_DISC_STATE_CHANGED_EVT:
            logf("gap %d %d", event, param->disc_st_chg.state);
            bt_discovering = param->disc_st_chg.state == ESP_BT_GAP_DISCOVERY_STARTED;
            if (!bt_discovering) {
                bt_probe_next = 0;
                bt_probe_paired();
            }
            button_queue_post(BUTTON_REDRAW, 0);
            return;
        case ESP_BT_GAP_AUTH_CMPL_EVT:
            logf("gap auth " ESP_BD_ADDR_STR " stat %d", ESP_BD_ADDR_HEX(param->auth_cmpl.bda), param->auth_cmpl.stat);
            bt_pair_req = BT_PAIR_NONE;
            if (param->auth_cmpl.stat == ESP_BT_STATUS_SUCCESS) {
                bt_set_status(false, "%s", str(LANG_BLUETOOTH_PAIRED_CONNECTING));
            } else {
                /* A half finished pairing leaves us with a key the other
                 * side doesn't have, and every later connection fails. Drop
                 * it so the next try pairs from scratch. */
                esp_bt_gap_remove_bond_device(param->auth_cmpl.bda);
                bt_connect_tries = 0; /* don't ask again on our own */
                bt_set_status(true, "%s", str(LANG_BLUETOOTH_PAIRING_FAILED));
            }
            return;
        /* We're connectable, so only pair with the device picked in the list */
        case ESP_BT_GAP_CFM_REQ_EVT: /* both sides show a code to compare */
            logf("gap cfm %06lu", (unsigned long)param->cfm_req.num_val);
            if (memcmp(param->cfm_req.bda, bt_target_addr, ESP_BD_ADDR_LEN) != 0)
                esp_bt_gap_ssp_confirm_reply(param->cfm_req.bda, false);
            else
                bt_pair_request(BT_PAIR_CONFIRM, param->cfm_req.bda, param->cfm_req.num_val);
            break;
        case ESP_BT_GAP_KEY_NOTIF_EVT: /* the other side types in our code */
            logf("gap key notif %06lu", (unsigned long)param->key_notif.passkey);
            if (memcmp(param->key_notif.bda, bt_target_addr, ESP_BD_ADDR_LEN) == 0)
                bt_pair_request(BT_PAIR_SHOW_CODE, param->key_notif.bda, param->key_notif.passkey);
            break;
        case ESP_BT_GAP_PIN_REQ_EVT: { /* old style PIN, often 0000 or 1234 */
            logf("gap pin req %d", param->pin_req.min_16_digit);
            if (memcmp(param->pin_req.bda, bt_target_addr, ESP_BD_ADDR_LEN) != 0) {
                esp_bt_pin_code_t pin_code = {0};
                esp_bt_gap_pin_reply(param->pin_req.bda, false, 0, pin_code);
            } else {
                bt_pair_request(BT_PAIR_PIN, param->pin_req.bda, 0);
            }
            break;
        }
        case ESP_BT_GAP_READ_REMOTE_NAME_EVT: {
            logf("gap %d %d", event, param->read_rmt_name.stat);
            if (param->read_rmt_name.stat == ESP_BT_STATUS_SUCCESS) {
                param->read_rmt_name.rmt_name[BT_MAX_NAME_LEN - 1] = 0;
                esp_bt_gap_set_bond_device_property(param->read_rmt_name.bda, "RbDeviceName", param->read_rmt_name.rmt_name, strlen(param->read_rmt_name.rmt_name));
            }
            for (int i = 0; i < BT_MAX_ENTRIES && bt_entries[i].valid; i++) {
                if (memcmp(bt_entries[i].addr, param->read_rmt_name.bda,
                           ESP_BD_ADDR_LEN) == 0) {
                    bt_entries[i].here =
                        param->read_rmt_name.stat == ESP_BT_STATUS_SUCCESS;
                    if (i == bt_probing)
                        bt_probing = -1;
                }
            }
            button_queue_post(BUTTON_REDRAW, 0);
            bt_probe_paired();
            break;
        }
        default:
            logf("gap %d", event);
            return;
    }
}

/* Settings > Bluetooth Settings > Forget Devices */
static int bt_forget_count;

static int bt_forget_action(int action, struct gui_synclist *lists)
{
    if (action != ACTION_STD_OK || bt_forget_count == 0)
        return action;
    bt_list_entry_t *e = &bt_entries[gui_synclist_get_sel_pos(lists)];
    if (!yesno_pop(str(LANG_BLUETOOTH_FORGET_CONFIRM)))
        return ACTION_REDRAW;
    if (bt_connected && memcmp(e->addr, bt_conn_addr, ESP_BD_ADDR_LEN) == 0)
        bt_disconnect_device(e->addr);
    bt_log("forget " ESP_BD_ADDR_STR " '%s'", ESP_BD_ADDR_HEX(e->addr), e->name);
    esp_bt_gap_remove_bond_device(e->addr);
    /* drop it from the list */
    memmove(e, e + 1, (char *)&bt_entries[BT_MAX_ENTRIES] - (char *)e);
    bt_entries[BT_MAX_ENTRIES].valid = false;
    bt_forget_count--;
    gui_synclist_set_nb_items(lists, bt_forget_count);
    if (bt_forget_count == 0)
        return ACTION_STD_CANCEL;
    return ACTION_REDRAW;
}

static const char *bt_forget_getname(int item, void *data, char *buf, size_t len)
{
    (void)data; (void)buf; (void)len;
    return bt_entries[item].name;
}

int bt_forget_devices(void)
{
    struct simplelist_info info;
    if (!bt_enable(false)) /* paired list lives in the stack's config */
        return 0;
    esp_bt_gap_cancel_discovery();
    /* rebuild bt_entries from the bonded list only */
    esp_bd_addr_t bonded[BT_MAX_ENTRIES];
    int n = BT_MAX_ENTRIES;
    esp_bt_gap_get_bond_device_list(&n, bonded);
    for (int i = 0; i < n; i++) {
        memcpy(bt_entries[i].addr, bonded[i], ESP_BD_ADDR_LEN);
        if (!bt_lookup_name(bonded[i], bt_entries[i].name, BT_MAX_NAME_LEN))
            strlcpy(bt_entries[i].name, str(LANG_BLUETOOTH_UNKNOWN_DEVICE), BT_MAX_NAME_LEN);
        bt_entries[i].rssi = -128;
        bt_entries[i].paired = true;
        bt_entries[i].here = false;
        bt_entries[i].valid = true;
    }
    bt_entries[n].valid = false;
    bt_forget_count = n;
    if (n == 0) {
        splash(HZ * 2, str(LANG_BLUETOOTH_NO_DEVICES));
        return 0;
    }
    simplelist_info_init(&info, str(LANG_BLUETOOTH_FORGET), n, NULL);
    info.action_callback = bt_forget_action;
    info.get_name = bt_forget_getname;
    simplelist_show_list(&info);
    return 0;
}

int bt_heap_info_action_callback(int action, struct gui_synclist *lists)
{
    (void)lists;
    switch (action) {
        case ACTION_NONE:
            return ACTION_REDRAW;
        default:
            return action;
    }
}

const char * bt_heap_info_getname(int selected_item, void * data, char * buffer, size_t buffer_len)
{
    (void)data;
    switch (selected_item) {
        case 0:
#ifndef SIMULATOR
            snprintf(buffer, buffer_len, "heap usage: %d/%d", get_used_size(btbuf), get_max_size(btbuf));
            return buffer;
#else
            return "this is sim build you dummy";
#endif
        case 1: {
            const uint8_t *addr = esp_bt_dev_get_address();
            if (addr) {
                snprintf(buffer, buffer_len, "MAC addr: " ESP_BD_ADDR_STR, ESP_BD_ADDR_HEX(addr));
                return buffer;
            } else {
                return "MAC addr: unknown";
            }
        }
        case 2:
            if (current_codec == &a2dp_codec_ldac) {
                return "current codec: LDAC";
            } else if (current_codec == &a2dp_codec_aptx_hd) {
                return "current codec: aptX HD";
            } else if (current_codec == &a2dp_codec_aptx) {
                return "current codec: aptX";
            } else if (current_codec == &a2dp_codec_sbc) {
                return "current codec: SBC";
            } else {
                return "current codec: unknown";
            }
        case 3:
            if (current_codec != NULL && current_codec->debug_info != NULL) {
                strcpy(buffer, "codec info: ");
                current_codec->debug_info(buffer + 12, buffer_len - 12);
                return buffer;
            } else {
                return "codec info: N/A";
            }
        case 4:
            snprintf(buffer, buffer_len, "real sink sampr: %lu", pcm_current_sink_caps()->samprs[pcm_get_current_sink()->configured_freq]);
            return buffer;
        default:
            return "Unknown item!!";
    }
}

bool bt_heap_info(void)
{
    struct simplelist_info info;

    simplelist_info_init(&info, "Bluetooth debug info:", 5, NULL);
    info.scroll_all = false;
    info.action_callback = bt_heap_info_action_callback;
    info.get_name = bt_heap_info_getname;
    return simplelist_show_list(&info);
}


/* The codec thread pulls PCM from the mixer (normally done on the IRQ
 * stack), runs the encoder and calls into Bluedroid; MIPS's 1 KiB
 * DEFAULT_STACK_SIZE overflowed after a while. */
#define BT_CODEC_STACK_SIZE (32 * 1024)
uint32_t bt_codec_stack[BT_CODEC_STACK_SIZE / sizeof(uint32_t)];
static unsigned int bt_codec_thread;


static void bt_codec_task(void)
{
    int64_t next_ms = (((int64_t)current_tick) * 1000) / HZ;
    while (esp_bluedroid_get_status() == ESP_BLUEDROID_STATUS_ENABLED && bt_current_state == ESP_A2D_AUDIO_STATE_STARTED) {
        uint64_t ticked = 0;
        do {
            if (ticked > (1000 / HZ)) {
                ticked %= (1000 / HZ);
                yield();
            }
            if (current_codec == NULL) {
                thread_exit();
                return;
            }
            current_codec->tick();
            next_ms += current_codec->get_period();
            ticked += current_codec->get_period();
        } while ((next_ms * HZ) / 1000 <= current_tick);
        sleep(((next_ms * HZ) / 1000) - current_tick);
    }
    if (current_codec == NULL) {
        thread_exit();
        return;
    }
    current_codec->feeding_flush();
    thread_exit();
}

bool bt_volume_on_device(void)
{
    return bt_connected && bt_abs_vol;
}

int bt_get_battery(void)
{
    if (!bt_connected)
        return -1;
    return bt_batt_pct;
}

/* %Bt: 0 off, 1 on, 2 connected, 3 streaming, 4 searching */
int bt_get_status_level(void)
{
    if (!bt_is_enabled())
        return 0;
    if (bt_discovering)
        return 4;
    if (!bt_connected)
        return 1;
    return bt_current_state == ESP_A2D_AUDIO_STATE_STARTED ? 3 : 2;
}

static esp_a2d_conn_hdl_t conn_hdl;
static bool sampr_switch_ongoing = false;
static struct semaphore sink_control_sem;
static struct event_queue sink_control_queue;
static esp_a2d_mcc_t new_pref_mcc;
struct pcm_sink bt_pcm_sink;
static esp_a2d_mcc_t peer_caps;

static int sink_suspended = 1;

bool bt_sink_suspend(void) {
    if (++sink_suspended == 1) {
        logf("suspending playback: sink locked");
        if (semaphore_wait(&sink_control_sem, TIMEOUT_NOBLOCK) == OBJ_WAIT_SUCCEEDED) {
            esp_a2d_media_ctrl(ESP_A2D_MEDIA_CTRL_SUSPEND);
        } else {
            queue_post(&sink_control_queue, 1, ESP_A2D_MEDIA_CTRL_SUSPEND);
        }
        return true;
    }
    return false;
}
bool bt_sink_resume(void) {
    if (--sink_suspended == 0) {
        logf("starting playback: sink unlocked");
        if (semaphore_wait(&sink_control_sem, TIMEOUT_NOBLOCK) == OBJ_WAIT_SUCCEEDED) {
            esp_a2d_media_ctrl(ESP_A2D_MEDIA_CTRL_START);
        } else {
            queue_post(&sink_control_queue, 1, ESP_A2D_MEDIA_CTRL_START);
        }
        return true;
    }
    return false;
}

/* One sample rate per connection. Changing it mid-stream needs an AVDTP
 * reconfigure; when the headphones didn't take it, the encoder ran at one
 * rate and the headphones at another (songs fast and high pitched).
 * 44.1 kHz is mandatory for SBC sinks and Rockbox resamples the rest. */
static unsigned long bt_pinned_rate[1];

/* want: rate the stream already runs at, 0 for none */
static void bt_pin_rate(esp_a2d_mcc_t *pref_mcc, unsigned long want)
{
    struct pcm_sink_caps *c = &bt_pcm_sink.caps;
    unsigned long rate = c->samprs[c->default_freq];
    for (int i = 0; i < c->num_samprs; i++)
        if (c->samprs[i] == SAMPR_44)
            rate = SAMPR_44;
    for (int i = 0; i < c->num_samprs; i++)
        if (want && c->samprs[i] == want)
            rate = want;
    current_codec->set_freq(rate, pref_mcc); /* encoder and offered config agree */
    bt_pinned_rate[0] = rate;
    c->samprs = bt_pinned_rate;
    c->num_samprs = 1;
    c->default_freq = 0;
    logf("codec %s pinned to %lu Hz", bt_codec_name(), rate);
}

static unsigned long bt_sbc_rate(const esp_a2d_mcc_t *m)
{
    switch (m->cie.sbc_info.samp_freq) {
        case ESP_A2D_SBC_CIE_SF_48K: return SAMPR_48;
        case ESP_A2D_SBC_CIE_SF_44K: return SAMPR_44;
        case ESP_A2D_SBC_CIE_SF_32K: return SAMPR_32;
        case ESP_A2D_SBC_CIE_SF_16K: return SAMPR_16;
    }
    return 0;
}

static bool bt_sbc_same(const esp_a2d_mcc_t *a, const esp_a2d_mcc_t *b)
{
    const typeof(a->cie.sbc_info) *x = &a->cie.sbc_info, *y = &b->cie.sbc_info;
    return x->samp_freq == y->samp_freq && x->ch_mode == y->ch_mode &&
           x->block_len == y->block_len && x->num_subbands == y->num_subbands &&
           x->alloc_mthd == y->alloc_mthd && x->min_bitpool == y->min_bitpool &&
           x->max_bitpool == y->max_bitpool;
}

static void bt_app_a2d_cb(esp_a2d_cb_event_t event, esp_a2d_cb_param_t *param) {
    switch (event) {
        case ESP_A2D_AUDIO_CFG_EVT:
            memcpy(&bt_open_cfg, &param->audio_cfg.mcc, sizeof(bt_open_cfg));
            bt_open_cfg_valid = true;
            logf("a2d cfg codec %d", bt_open_cfg.codec_type);
            return;
        case ESP_A2D_CONNECTION_STATE_EVT:
            logf("a2d conn state %d rsn %d " ESP_BD_ADDR_STR, param->conn_stat.state, param->conn_stat.disc_rsn, ESP_BD_ADDR_HEX(param->conn_stat.remote_bda));
            if (param->conn_stat.state == ESP_A2D_CONNECTION_STATE_CONNECTED) {
                if (memcmp(bt_target_addr, param->conn_stat.remote_bda, ESP_BD_ADDR_LEN) != 0
                    && !bt_lookup_name(param->conn_stat.remote_bda, bt_target_name, sizeof(bt_target_name)))
                    bt_target_name[0] = 0;
                memcpy(bt_target_addr, param->conn_stat.remote_bda, ESP_BD_ADDR_LEN);
                memcpy(bt_conn_addr, param->conn_stat.remote_bda, ESP_BD_ADDR_LEN);
                bt_save_last(bt_target_addr);
                bt_connected = true;
                bt_connect_tries = 0;
                bt_batt_pct = -1;
                esp_hf_ag_slc_connect(param->conn_stat.remote_bda); /* battery */
                bt_set_status(true, str(LANG_BLUETOOTH_CONNECTED),
                              bt_target_name[0] ? bt_target_name
                                                : (const char *)str(LANG_BLUETOOTH_HEADPHONES));
                semaphore_init(&sink_control_sem, 1, 0);
                queue_init(&sink_control_queue, false);
                sink_suspended = 1;
                sampr_switch_ongoing = false;
                bt_current_state = ESP_A2D_AUDIO_STATE_SUSPEND;
                esp_bt_gap_read_remote_name(param->conn_stat.remote_bda);
            } else if (param->conn_stat.state == ESP_A2D_CONNECTION_STATE_DISCONNECTED) {
                bt_open_cfg_valid = false;
                if (bt_connected && bt_switching) {
                    bt_switching = false;
                    bt_set_status(false, str(LANG_BLUETOOTH_CONNECTING), bt_target_name);
                    esp_a2d_source_connect(bt_target_addr);
                } else if (bt_connected) {
                    bt_set_status(true, "%s", str(param->conn_stat.disc_rsn == ESP_A2D_DISC_RSN_NORMAL
                                  ? LANG_BLUETOOTH_DISCONNECTED
                                  : LANG_BLUETOOTH_CONNECTION_LOST));
                } else if (bt_connect_tries > 0 && bt_connect_tries < 3) {
                    /* Headphones busy with another device (a phone) only
                     * listen for new connections now and then, so one page
                     * often misses. Phones retry too. */
                    bt_connect_tries++;
                    bt_set_status(false, str(LANG_BLUETOOTH_CONNECTING_TRY), bt_target_name, bt_connect_tries);
                    esp_a2d_source_connect(bt_target_addr);
                } else {
                    bt_connect_tries = 0;
                    bt_resume_after_switch = false;
                    bt_set_status(true, "%s", str(LANG_BLUETOOTH_COULD_NOT_CONNECT));
                }
                bt_connected = false;
                bt_idle_since = current_tick;
                bt_avrc_play_status_registered = false;
            }
            if (param->conn_stat.state == ESP_A2D_CONNECTION_STATE_DISCONNECTED || param->conn_stat.state == ESP_A2D_CONNECTION_STATE_DISCONNECTING) {
                if (current_codec != NULL) {
                    bt_current_state = ESP_A2D_AUDIO_STATE_SUSPEND;
                    current_codec->deinit();
                    current_codec = NULL;
                    /* Pause on Unplug acts on the going */
                    bt_to_builtin(false);
                }
            }
            return;
        case ESP_A2D_MEDIA_CTRL_ACK_EVT:
            logf("a2d %d %d %d", event, param->media_ctrl_stat.cmd, param->media_ctrl_stat.status);
            if (param->media_ctrl_stat.cmd == ESP_A2D_MEDIA_CTRL_CHECK_SRC_RDY) {
                /* Pause on Unplug's resume and the Bluetooth Sound set
                 * follow the arrival */
                mixer_switch_sink(PCM_SINK_BLUETOOTH);
                setvol(); /* BT uses software volume */
                if (bt_resume_after_switch) { /* switched devices mid song */
                    bt_resume_after_switch = false;
                    button_queue_post(BUTTON_MULTIMEDIA_PLAY, 0);
                }
            } else if (sampr_switch_ongoing && param->media_ctrl_stat.cmd == ESP_A2D_MEDIA_CTRL_SUSPEND) {
                esp_a2d_source_set_pref_mcc(conn_hdl, &new_pref_mcc);
            }
            if (param->media_ctrl_stat.cmd == ESP_A2D_MEDIA_CTRL_SUSPEND && param->media_ctrl_stat.status == ESP_A2D_MEDIA_CTRL_ACK_SUCCESS) {
                bt_current_state = ESP_A2D_AUDIO_STATE_SUSPEND;
            } else if (param->media_ctrl_stat.cmd == ESP_A2D_MEDIA_CTRL_START && param->media_ctrl_stat.status == ESP_A2D_MEDIA_CTRL_ACK_SUCCESS) {
                /* The last start's thread is gone before this one takes
                 * its stack: it ends within a codec period once it sees
                 * the stream suspended */
                if (bt_codec_thread) {
                    bt_current_state = ESP_A2D_AUDIO_STATE_SUSPEND;
                    thread_wait(bt_codec_thread);
                    bt_codec_thread = 0;
                }
                bt_current_state = ESP_A2D_AUDIO_STATE_STARTED;
                bt_hci_log_stop_after(1500); /* setup + first ~10 s of audio */
                bt_set_status(false, str(LANG_BLUETOOTH_STREAMING), bt_codec_name());
                current_codec->feeding_reset();
                bt_codec_thread = create_thread(bt_codec_task, bt_codec_stack, BT_CODEC_STACK_SIZE, 0, "bt_codec" IF_PRIO(, PRIORITY_BLUETOOTH));
            }
            struct queue_event ev;
            queue_wait_w_tmo(&sink_control_queue, &ev, TIMEOUT_NOBLOCK);
            if (ev.id == 1) {
                esp_a2d_media_ctrl(ev.data);
            } else if (ev.id == SYS_TIMEOUT) {
                semaphore_release(&sink_control_sem);
            }
            return;
        case ESP_A2D_REPORT_SNK_CODEC_CAPS_EVT: {
            if (current_codec == NULL)
                return; /* no usable codec, already disconnecting */
            esp_a2d_mcc_t pref_mcc;
            struct a2dp_peer_info peer_info = {
                .peer_mtu = param->a2d_report_snk_codec_caps_stat.mtu,
                .peer_caps = &peer_caps,
                .conn_hdl = param->a2d_report_snk_codec_caps_stat.conn_hdl,
                .is_edr = btc_av_is_peer_edr(),
            };
            conn_hdl = param->a2d_report_snk_codec_caps_stat.conn_hdl;
            /* The stream is already open by now. Asking for different
             * settings means an AVDTP reconfigure, and some speakers (a
             * Google Nest) reject that, which closes the connection. So if
             * the stream was opened with SBC, stay inside its settings and
             * keep it when we can. */
            bool keep = bt_open_cfg_valid && current_codec == &a2dp_codec_sbc &&
                        bt_open_cfg.codec_type == ESP_A2D_MCT_SBC;
            if (keep) {
                peer_caps.cie.sbc_info.min_bitpool = MAX(peer_caps.cie.sbc_info.min_bitpool,
                                                         bt_open_cfg.cie.sbc_info.min_bitpool);
                peer_caps.cie.sbc_info.max_bitpool = MIN(peer_caps.cie.sbc_info.max_bitpool,
                                                         bt_open_cfg.cie.sbc_info.max_bitpool);
            }
            current_codec->init(&bt_pcm_sink.caps, &peer_info, &pref_mcc);
            bt_pin_rate(&pref_mcc, keep ? bt_sbc_rate(&bt_open_cfg) : 0);
            if (keep && bt_sbc_same(&pref_mcc, &bt_open_cfg)) {
                logf("keeping the stream config, no reconfigure");
                esp_a2d_media_ctrl(ESP_A2D_MEDIA_CTRL_CHECK_SRC_RDY);
                break;
            }
            esp_err_t ret = esp_a2d_source_set_pref_mcc(param->a2d_report_snk_codec_caps_stat.conn_hdl, &pref_mcc);
            if (ret != ESP_OK) {
                bt_log("set pref mcc failed (%d)", ret);
                esp_a2d_source_disconnect(bt_target_addr);
            }
            break;
        }
        case ESP_A2D_REPORT_SNK_ALL_CODEC_CAPS_EVT: {
            logf("a2d %d %d", event, param->a2d_report_snk_all_codec_caps_stat.sep_num);
            bool done = false;
            /* Settings > Preferred Codec first, then best to worst */
            static struct a2dp_codec *const pref_codecs[] = {
                NULL, &a2dp_codec_ldac, &a2dp_codec_aptx_hd, &a2dp_codec_aptx, &a2dp_codec_sbc,
            };
            struct a2dp_codec *order[NUM_CODECS + 1];
            int n = 0;
            if (global_settings.bt_codec > 0 && global_settings.bt_codec < 5)
                order[n++] = pref_codecs[global_settings.bt_codec];
            for (int i = 0; i < NUM_CODECS; i++)
                if (n == 0 || codec_list[i] != order[0])
                    order[n++] = codec_list[i];
            for (int codec_idx = 0; codec_idx < n; codec_idx++) {
                current_codec = order[codec_idx];
                for (uint32_t i = 0; i < param->a2d_report_snk_all_codec_caps_stat.sep_num; i++) {
                    esp_a2d_mcc_t *sink_mcc = &param->a2d_report_snk_all_codec_caps_stat.sep_mcc[i].mcc;
                    if (current_codec->is_acceptable(sink_mcc)) {
                        memcpy(&peer_caps, sink_mcc, sizeof(esp_a2d_mcc_t));
                        done = true;
                        break;
                    }
                }
                if (done) {
                    break;
                }
            }
            if (!done) {
                current_codec = NULL;
                bt_set_status(true, "%s", str(LANG_BLUETOOTH_NO_CODEC));
                esp_a2d_source_disconnect(bt_target_addr);
                return;
            }
            logf("codec chosen: %s", bt_codec_name());
            break;
        }
        case ESP_A2D_SRC_SET_PREF_MCC_EVT:
            logf("a2d %d %d", event, param->a2d_set_pref_mcc_stat.set_status);
            if (param->a2d_set_pref_mcc_stat.set_status != ESP_BT_STATUS_SUCCESS)
                bt_log("headphones rejected the codec config (%d)",
                       param->a2d_set_pref_mcc_stat.set_status);
            if (sampr_switch_ongoing) {
                sampr_switch_ongoing = false;
                logf("starting playback: sampr switch done");
                bt_sink_resume();
            } else {
                esp_a2d_media_ctrl(ESP_A2D_MEDIA_CTRL_CHECK_SRC_RDY);
            }
            return;
        case ESP_A2D_AUDIO_STATE_EVT:
            logf("a2d %d %d\n", event, param->audio_stat.state);
        default:
            logf("a2d %d\n", event);
        return;
    }
}

static esp_avrc_playback_stat_t bt_play_status(void)
{
    int st = audio_status();
    if (!(st & AUDIO_STATUS_PLAY))
        return ESP_AVRC_PLAYBACK_STOPPED;
    return (st & AUDIO_STATUS_PAUSE) ? ESP_AVRC_PLAYBACK_PAUSED : ESP_AVRC_PLAYBACK_PLAYING;
}

/* tell the headphones we started/stopped (they re-register after each) */
static void bt_notify_play_status(esp_avrc_playback_stat_t st)
{
    if (!bt_avrc_play_status_registered)
        return;
    bt_avrc_play_status_registered = false;
    esp_avrc_rn_param_t rn = { .playback = st };
    logf("avrc-tg notify play status %d", st);
    esp_avrc_tg_send_rn_rsp(ESP_AVRC_RN_PLAY_STATUS_CHANGE, ESP_AVRC_RN_RSP_CHANGED, &rn);
}

/* AVRCP absolute volume: when the headphones confirm they handle volume,
 * the volume keys drive their amplifier and we send full-scale audio (better
 * quality, and the headphones' own buttons move our volume). Until they
 * confirm a SetAbsoluteVolume, software volume stays in charge. */
static uint8_t bt_avrc_tl;

static uint8_t bt_next_tl(void)
{
    bt_avrc_tl = (bt_avrc_tl + 1) & 0x0F;
    return bt_avrc_tl;
}

/* volume setting value -> centibels */
static int bt_vol_to_cb(int v)
{
    int cb = v * 10;
    for (int d = sound_numdecimals(SOUND_VOLUME); d > 0; d--)
        cb /= 10;
    return cb;
}

/* centibels -> AVRCP 0..127, linear in dB over our volume range */
static int bt_cb_to_avrc(int cb)
{
    int lo = bt_vol_to_cb(sound_min(SOUND_VOLUME));
    int hi = bt_vol_to_cb(sound_max(SOUND_VOLUME));
    if (cb == PCM_MUTE_LEVEL || cb <= lo)
        return 0;
    if (cb >= hi)
        return 127;
    return ((cb - lo) * 127 + (hi - lo) / 2) / (hi - lo);
}

/* AVRCP 0..127 -> volume setting value, snapped to a volume step */
static int bt_avrc_to_vol(int a)
{
    int lo = sound_min(SOUND_VOLUME), hi = sound_max(SOUND_VOLUME);
    int step = sound_steps(SOUND_VOLUME);
    int v = lo + ((hi - lo) * a + 63) / 127;
    v = lo + ((v - lo + step / 2) / step) * step;
    return MIN(v, hi);
}

/* pcm_sink set_volume op, called from audiohw_set_volume */
static void bt_sink_set_volume(int l, int r)
{
    if (!bt_abs_vol) {
        pcm_set_master_volume(l, r);
        return;
    }
    int vol = MAX(l, r);
    if (vol == PCM_MUTE_LEVEL) {
        pcm_set_master_volume(PCM_MUTE_LEVEL, PCM_MUTE_LEVEL);
    } else {
        /* full scale; keep only the balance in software */
        pcm_set_master_volume(l == PCM_MUTE_LEVEL ? l : l - vol,
                              r == PCM_MUTE_LEVEL ? r : r - vol);
    }
    int a = bt_cb_to_avrc(vol);
    if (a != bt_abs_vol_sent) {
        bt_abs_vol_sent = a;
        esp_avrc_ct_send_set_absolute_volume_cmd(bt_next_tl(), a);
    }
}

/* the headphones changed volume (their buttons): follow it */
static void bt_follow_remote_volume(int a)
{
    if (a == bt_abs_vol_sent)
        return;
    int v = bt_avrc_to_vol(a);
    /* what bt_sink_set_volume will compute, so it doesn't echo back */
    bt_abs_vol_sent = bt_cb_to_avrc(bt_vol_to_cb(v));
    logf("avrc-ct remote volume %d -> %d", a, v);
    sound_set_volume(v);
}

static void bt_app_avrc_ct_cb(esp_avrc_ct_cb_event_t event, esp_avrc_ct_cb_param_t *param)
{
    switch (event) {
        case ESP_AVRC_CT_CONNECTION_STATE_EVT:
            logf("avrc-ct conn %d", param->conn_stat.connected);
            if (!param->conn_stat.connected && bt_abs_vol) {
                bt_abs_vol = false;
                bt_abs_vol_sent = -1;
                setvol(); /* back to software volume */
            }
            break;
        case ESP_AVRC_CT_REMOTE_FEATURES_EVT:
            logf("avrc-ct feat 0x%lx tg 0x%x", (unsigned long)param->rmt_feats.feat_mask,
                 param->rmt_feats.tg_feat_flag);
            /* AVRCP 1.4 advanced control + category 2 (amplifier) */
            if ((param->rmt_feats.feat_mask & ESP_AVRC_FEAT_ADV_CTRL) &&
                (param->rmt_feats.tg_feat_flag & ESP_AVRC_FEAT_FLAG_CAT2)) {
                esp_avrc_ct_send_register_notification_cmd(bt_next_tl(),
                                                            ESP_AVRC_RN_VOLUME_CHANGE, 0);
                /* offer our current volume; we switch over once they ack */
                bt_abs_vol_sent = bt_cb_to_avrc(bt_vol_to_cb(global_status.volume));
                esp_avrc_ct_send_set_absolute_volume_cmd(bt_next_tl(), bt_abs_vol_sent);
            }
            break;
        case ESP_AVRC_CT_SET_ABSOLUTE_VOLUME_RSP_EVT:
            logf("avrc-ct abs vol ack %d", param->set_volume_rsp.volume);
            if (!bt_abs_vol) {
                bt_abs_vol = true;
                bt_log("volume sync on");
                setvol(); /* digital volume to full scale */
            }
            bt_follow_remote_volume(param->set_volume_rsp.volume);
            break;
        case ESP_AVRC_CT_CHANGE_NOTIFY_EVT:
            if (param->change_ntf.event_id == ESP_AVRC_RN_VOLUME_CHANGE) {
                /* each notification needs a new registration */
                esp_avrc_ct_send_register_notification_cmd(bt_next_tl(),
                                                            ESP_AVRC_RN_VOLUME_CHANGE, 0);
                if (bt_abs_vol)
                    bt_follow_remote_volume(param->change_ntf.event_parameter.volume);
            }
            break;
        default:
            logf("avrc-ct %d", event);
            break;
    }
}

/* AVRCP now-playing info (rb_avrc.h): called from the BTC thread when a
 * car stereo / watch asks for the title etc. */
void rb_avrc_get_track_info(rb_avrc_track_info_t *info)
{
    memset(info, 0, sizeof(*info));
    info->play_status = bt_play_status();
    struct mp3entry *id3 = audio_current_track();
    if (!id3 || !(audio_status() & AUDIO_STATUS_PLAY))
        return;
    const char *title = id3->title;
    if (!title || !*title) { /* untagged: use the file name */
        title = strrchr(id3->path, '/');
        title = title ? title + 1 : id3->path;
    }
    info->has_track = true;
    strlcpy(info->title, title, sizeof(info->title));
    strlcpy(info->artist, id3->artist ? id3->artist :
                          (id3->albumartist ? id3->albumartist : ""), sizeof(info->artist));
    strlcpy(info->album, id3->album ? id3->album : "", sizeof(info->album));
    strlcpy(info->genre, id3->genre_string ? id3->genre_string : "", sizeof(info->genre));
    info->track_no = playlist_get_display_index();
    info->total_tracks = playlist_amount();
    info->length_ms = id3->length;
    info->position_ms = id3->elapsed;
}

/* PLAYBACK_EVENT_TRACK_CHANGE: let displays fetch the new title */
static void bt_track_changed(unsigned short id, void *data)
{
    (void)id; (void)data;
    if (!bt_avrc_track_registered)
        return;
    bt_avrc_track_registered = false; /* the controller re-registers */
    esp_avrc_rn_param_t rn;
    memset(rn.elm_id, 0, sizeof(rn.elm_id));
    esp_avrc_tg_send_rn_rsp(ESP_AVRC_RN_TRACK_CHANGE, ESP_AVRC_RN_RSP_CHANGED, &rn);
}

static void bt_app_avrc_tg_cb(esp_avrc_tg_cb_event_t event, esp_avrc_tg_cb_param_t *param) {
    switch (event) {
        case ESP_AVRC_TG_CONNECTION_STATE_EVT:
            logf("avrc-tg %d %d", event, param->conn_stat.connected);
            break;
        case ESP_AVRC_TG_REMOTE_FEATURES_EVT:
            logf("avrc-tg %d %d %d", event, param->rmt_feats.ct_feat_flag, param->rmt_feats.feat_mask);
            break;
        case ESP_AVRC_TG_PASSTHROUGH_CMD_EVT:
            logf("avrc-tg %d %d %d", event, param->psth_cmd.key_code, param->psth_cmd.key_state);
            if (param->psth_cmd.key_state == 1) {
                switch (param->psth_cmd.key_code) {
                    /* explicit, never toggle: in-ear detection sends these */
                    case ESP_AVRC_PT_CMD_PLAY:
                        button_queue_post(BUTTON_MULTIMEDIA_PLAY, 0);
                        break;
                    case ESP_AVRC_PT_CMD_PAUSE:
                        button_queue_post(BUTTON_MULTIMEDIA_PAUSE, 0);
                        break;
                    case ESP_AVRC_PT_CMD_STOP:
                        button_queue_post(BUTTON_MULTIMEDIA_STOP, 0);
                        break;
                    case ESP_AVRC_PT_CMD_FORWARD:
                        button_queue_post(BUTTON_MULTIMEDIA_NEXT, 0);
                        break;
                    case ESP_AVRC_PT_CMD_BACKWARD:
                        button_queue_post(BUTTON_MULTIMEDIA_PREV, 0);
                        break;
                    case ESP_AVRC_PT_CMD_REWIND:
                        button_queue_post(BUTTON_MULTIMEDIA_REW, 0);
                        break;
                    case ESP_AVRC_PT_CMD_FAST_FORWARD:
                        button_queue_post(BUTTON_MULTIMEDIA_FFWD, 0);
                        break;
                }
            }
            break;
        case ESP_AVRC_TG_REGISTER_NOTIFICATION_EVT:
            logf("avrc-tg %d %d", event, param->reg_ntf.event_id);
            if (param->reg_ntf.event_id == ESP_AVRC_RN_TRACK_CHANGE) {
                esp_avrc_rn_param_t rn;
                /* 0 = a track is selected, all 0xFF = none */
                memset(rn.elm_id, (audio_status() & AUDIO_STATUS_PLAY) ? 0x00 : 0xFF, sizeof(rn.elm_id));
                bt_avrc_track_registered = true;
                esp_avrc_tg_send_rn_rsp(ESP_AVRC_RN_TRACK_CHANGE, ESP_AVRC_RN_RSP_INTERIM, &rn);
            }
            if (param->reg_ntf.event_id == ESP_AVRC_RN_PLAY_STATUS_CHANGE) {
                esp_avrc_rn_param_t rn = { .playback = bt_play_status() };
                bt_avrc_play_status_registered = true;
                esp_avrc_tg_send_rn_rsp(ESP_AVRC_RN_PLAY_STATUS_CHANGE, ESP_AVRC_RN_RSP_INTERIM, &rn);
            }
            break;
        default:
            logf("avrc-tg %d", event);
            return;
    }
}

static const void *pcm_data_start = NULL;
static size_t  pcm_data_size = 0;
static int     audio_locked = 0;
struct pcm_sink bt_pcm_sink;

void bt_sink_init(void) {
}

void bt_sink_postinit(void) {
}

void bt_sink_lock(void) {
    audio_locked++;
}

void bt_sink_unlock(void) {
    audio_locked--;
}

void bt_sink_set_freq(uint16_t freq) {
    /* the rate is pinned per connection (bt_pin_rate): nothing to switch */
    if (current_codec == NULL || bt_pcm_sink.caps.num_samprs <= 1)
        return;
    sampr_switch_ongoing = true;

    logf("suspending playback: sampr switch start, to %d", freq);

    bt_sink_suspend();
    current_codec->set_freq(bt_pcm_sink.caps.samprs[freq], &new_pref_mcc);

    if (bt_current_state == ESP_A2D_AUDIO_STATE_SUSPEND) {
        esp_a2d_source_set_pref_mcc(conn_hdl, &new_pref_mcc);
    }
}

void bt_sink_play(const void* addr, size_t size) {
    pcm_data_start = addr;
    pcm_data_size = size;
    logf("starting playback: starting to play");
    bt_notify_play_status(ESP_AVRC_PLAYBACK_PLAYING);
    bt_sink_resume();
    pcm_play_dma_status_callback(PCM_DMAST_STARTED);
}

void bt_sink_stop(void) {
    pcm_data_start = NULL;
    pcm_data_size = 0;
    logf("suspending playback: stopped playing");
    bt_notify_play_status((audio_status() & AUDIO_STATUS_PLAY) ? ESP_AVRC_PLAYBACK_PAUSED
                                                                : ESP_AVRC_PLAYBACK_STOPPED);
    bt_sink_suspend();
}

static bool get_new_buf_maybe(void) {
    bool ret = pcm_play_dma_complete_callback(PCM_DMAST_OK, &pcm_data_start, &pcm_data_size);
    if (ret) {
        pcm_play_dma_status_callback(PCM_DMAST_STARTED);
    }
    return ret;
}

size_t bt_read_pcm(uint8_t *buf, size_t len) {
    if (len <= 0 || buf == NULL) {
        return 0;
    }
    size_t written = 0;
    if (pcm_data_start != NULL && audio_locked == 0) {
        while (len > 0 && (pcm_data_size > 0 || get_new_buf_maybe())) {
            size_t sent = MIN(pcm_data_size, len);
            memcpy(buf, pcm_data_start, sent);
            pcm_scale_buffer_16((int16_t *)buf, sent); /* BT volume */
            pcm_data_start += sent;
            pcm_data_size -= sent;
            buf += sent;
            len -= sent;
            written += sent;
        }
    } else {
        // Transmit digital silence
        written = len;
        memset(buf, 0, len);
    }
    return written;
}

struct pcm_sink bt_pcm_sink = {
    .caps = {
        .samprs       = NULL,
        .num_samprs   = -1,
        .default_freq = -1,
        .volume_type  = -1,
    },
    .ops = {
        .init     = bt_sink_init,
        .postinit = bt_sink_postinit,
        .set_freq = bt_sink_set_freq,
        .lock     = bt_sink_lock,
        .unlock   = bt_sink_unlock,
        .play     = bt_sink_play,
        .stop     = bt_sink_stop,
        .set_volume = bt_sink_set_volume,
    },
};
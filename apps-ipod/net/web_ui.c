/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * What the web server has the UI thread do. A setting's callback, a sound
 * profile or EQ preset (which reapply the sound, and can start a correction
 * fit), a theme setting (which reloads the theme) and power all belong to
 * the UI thread, so the server posts SYS_WEB_CALL to the button queue, as
 * the Theme IDE posts its own, and default_event_handler() runs it from
 * whatever screen is showing. One at a time: the request is answered 202,
 * and the change shows in the player's state.
 *
 * Parts: asking; settings; doing it.
 ****************************************************************************/
#include <stdio.h>
#include "string-extra.h"
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "button.h"
#include "powermgmt.h"
#include "sound.h"
#include "lang.h"
#include "rbpaths.h"
#include "settings.h"
#include "settings/settings_list.h"
#include "widgets/splash.h"
#include "screens/settings/sound_profiles.h"
#include "net/web_ui.h"

#define NAME_MAX_LEN            64

static char call_name[NAME_MAX_LEN];
static char call_value[MAX_PATH];
static volatile bool pending;

/* Asking */

bool web_ui_post(enum web_ui_call call, const char *name, const char *value)
{
    if(pending)
        return false;
    strlcpy(call_name, name ? name : "", sizeof(call_name));
    strlcpy(call_value, value ? value : "", sizeof(call_value));
    pending = true;
    button_queue_post(SYS_WEB_CALL, call);
    return true;
}

/* Settings */

/* Set as a .cfg line sets it, then its callback run as the menu runs it */
static void apply_setting(void)
{
    const struct settings_list *s = find_setting_by_cfgname(call_name);
    uint32_t flags;
    bool theme = false;

    if(!s || !string_to_cfg(call_name, call_value, &theme))
        return;
    flags = s->flags;
    if((flags & F_BOOL_SETTING) == F_BOOL_SETTING) {
        if(s->bool_setting->option_callback)
            s->bool_setting->option_callback(*(bool *)s->setting);
    } else if(flags & F_CHOICE_SETTING) {
        if(s->choice_setting->option_callback)
            s->choice_setting->option_callback(*(int *)s->setting);
    } else if(flags & F_INT_SETTING) {
        if(s->int_setting->option_callback)
            s->int_setting->option_callback(*(int *)s->setting);
    } else if(flags & F_TABLE_SETTING) {
        if(s->table_setting->option_callback)
            s->table_setting->option_callback(*(int *)s->setting);
    }
    if(flags & F_T_SOUND)
        sound_set(s->sound_setting->setting, *(int *)s->setting);
    if(flags & (F_SOUNDSETTING | F_EQSETTING)) {
        sound_settings_apply();
        settings_apply_dsp();
    }
    if(theme)
        settings_apply(true);
    settings_save();
}

/* Doing it */

void web_ui_event(intptr_t call)
{
    static char path[MAX_PATH];

    switch(call) {
    case WEB_UI_SPLASH:
        splashf(HZ * 2, "%s: podbox.local", str(LANG_NETWORK_CONNECTED));
        break;
    case WEB_UI_SETTING:
        apply_setting();
        break;
    case WEB_UI_SOUND_PROFILE:
        sound_profile_load_quiet(call_name);
        break;
    case WEB_UI_EQ_PRESET:
        snprintf(path, sizeof(path), EQS_DIR "/%s.cfg", call_name);
        settings_load_config(path, true);
        break;
    case WEB_UI_POWER_OFF:
        sys_poweroff();
        break;
    case WEB_UI_REBOOT:
        sys_reboot();
        break;
    }
    pending = false;
}

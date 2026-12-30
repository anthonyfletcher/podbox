/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Sound profiles: everything in Sound Settings but the volume, saved under a
 * name in SOUND_PROFILE_DIR and loaded while music plays. A profile is an
 * ordinary .cfg, so the file browser loads one too.
 *
 * Loading reads the file without settings_apply(), which would read the
 * fonts, the language and the icons again; only the sound is applied.
 *
 * Parts, in order:
 *   - the folder, and loading and saving one profile
 *   - the list, its context menu, and the screen
 *   - Next Sound Profile
 ****************************************************************************/

#include "config.h"
#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include "string-extra.h"
#include "system.h"
#include "file.h"
#include "dir.h"
#include "general.h"
#include "rbpaths.h"
#include "lang.h"
#include "input/action.h"
#include "settings/settings.h"
#include "widgets/list.h"
#include "widgets/menu.h"
#include "widgets/splash.h"
#include "widgets/yesno.h"
#include "widgets/keyboard.h"
#include "system/app_util.h"
#include "system/activity.h"
#include "sound_profiles.h"

#define SOUND_PROFILE_DIR ROCKBOX_DIR "/sound"
#define PROFILES_MAX      32
#define NAME_MAX_LEN      (MAX_FILENAME + 1)

/** the folder, and loading and saving one profile **/

static char names[PROFILES_MAX][NAME_MAX_LEN];
static int count;

/* The .cfg names in SOUND_PROFILE_DIR, extension dropped, in order. */
static void read_profiles(void)
{
    DIR *dir = opendir(SOUND_PROFILE_DIR);
    struct dirent *entry;

    count = 0;
    if (!dir)
        return;
    while ((entry = readdir(dir)) && count < PROFILES_MAX)
    {
        struct dirinfo info = dir_get_info(dir, entry);
        size_t len = strlen(entry->d_name);
        char name[NAME_MAX_LEN];
        int i;

        if ((info.attribute & ATTR_DIRECTORY) || len < 5
            || len - 4 >= NAME_MAX_LEN
            || strcasecmp(entry->d_name + len - 4, ".cfg")
            || (entry->d_name[0] == '.' && entry->d_name[1] == '_'))
            continue;
        strmemccpy(name, entry->d_name, len - 3);
        for (i = count; i > 0 && strcasecmp(names[i - 1], name) > 0; i--)
            ;
        memmove(names[i + 1], names[i], (count - i) * NAME_MAX_LEN);
        strcpy(names[i], name);
        count++;
    }
    closedir(dir);
}

/* The list's index of the profile last loaded or saved, or -1 */
static int current(void)
{
    for (int i = 0; i < count; i++)
        if (!strcasecmp(names[i], global_settings.sound_profile))
            return i;
    return -1;
}

static void profile_path(char *path, size_t len, const char *name)
{
    snprintf(path, len, SOUND_PROFILE_DIR "/%s.cfg", name);
}

static void set_current(const char *name)
{
    strmemccpy(global_settings.sound_profile, name,
               sizeof global_settings.sound_profile);
    settings_save();
}

bool sound_profile_load_quiet(const char *name)
{
    static char path[MAX_PATH];     /* off the stack under the config's */
    /* An older profile carries these two, and changing either remakes the
     * audio buffer: they keep their values */
    int crossfade = global_settings.crossfade;
    int play_frequency = global_settings.play_frequency;

    profile_path(path, sizeof path, name);
    if (!settings_load_config(path, false))
        return false;
    global_settings.crossfade = crossfade;
    global_settings.play_frequency = play_frequency;
    sound_settings_apply();
    settings_apply_dsp();
    set_current(name);
    return true;
}

/* Loads the profile and says its name, or that it failed. UI thread. */
static void load(const char *name)
{
    if (sound_profile_load_quiet(name))
        splashf(HZ, "%s", name);
    else
        splash(HZ, ID2P(LANG_FAILED));
}

/* Asks before replacing a file when `ask` */
static bool save(const char *name, bool ask)
{
    char path[MAX_PATH];
    bool ok;

    if (!dir_exists(SOUND_PROFILE_DIR))
        mkdir(SOUND_PROFILE_DIR);
    profile_path(path, sizeof path, name);
    if (ask && file_exists(path) && !yesno_pop(ID2P(LANG_REALLY_OVERWRITE)))
        return false;

    ok = settings_write_sound_profile(path);
    splash(HZ, ok ? ID2P(LANG_SETTINGS_SAVED) : ID2P(LANG_FAILED));
    if (ok)
        set_current(name);
    return ok;
}

/* Save Current Sound..., on a free numbered name the keyboard can change */
static void save_new(void)
{
    char path[MAX_PATH];
    char name[NAME_MAX_LEN];
    const char *made;

    if (!dir_exists(SOUND_PROFILE_DIR))
        mkdir(SOUND_PROFILE_DIR);
    /* Cased as the wheel keyboard types, so a letter retyped matches */
    const char *base = global_settings.capitalise_words ? "Sound" : "SOUND";

    made = create_numbered_filename(path, SOUND_PROFILE_DIR, base, ".cfg",
                                    2 IF_CNFN_NUM_(, NULL));
    strmemccpy(name, made ? strrchr(made, '/') + 1 : base, sizeof name);
    if (made)
        name[strlen(name) - 4] = '\0';      /* ".cfg" */
    if (dialog_input(str(LANG_SOUND_PROFILE_SAVE), name, sizeof name)
        || !name[0])
        return;
    save(name, true);
}

/* UI thread */
static void rename_profile(int i)
{
    static char from[MAX_PATH], to[MAX_PATH];
    static char name[NAME_MAX_LEN];
    bool was_current = i == current();

    strmemccpy(name, names[i], sizeof name);
    if (dialog_input(str(LANG_RENAME), name, sizeof name) || !name[0]
        || !strcmp(name, names[i]))
        return;
    profile_path(from, sizeof from, names[i]);
    profile_path(to, sizeof to, name);
    /* FAT finds the old file under a name that differs only in case */
    if ((strcasecmp(name, names[i]) && file_exists(to))
        || rename(from, to) < 0)
    {
        splash(HZ, ID2P(LANG_FAILED));
        return;
    }
    if (was_current)
        set_current(name);
}

static void delete_profile(int i)
{
    char path[MAX_PATH];

    if (confirm_delete_yesno(names[i], str(LANG_SOUND_PROFILES)) != YESNO_YES)
        return;
    if (i == current())
        set_current("");
    profile_path(path, sizeof path, names[i]);
    remove(path);
}

/** the list, its context menu, and the screen **/

/* Row 0 is Save Current Sound...; the profiles follow it */
static const char *row_name(int item, void *data, char *buf, size_t len)
{
    (void)data; (void)buf; (void)len;
    if (item == 0)
        return str(LANG_SOUND_PROFILE_SAVE);
    return names[item - 1];
}

static enum list_row_kind row_kind(int item, void *data)
{
    (void)data;
    return item == 0 ? LIST_ROW_ACTION : LIST_ROW_FILE;
}

/* Context menu on a profile. A change re-reads the folder, so the list may
 * have gained or lost a row. */
static int row_action(int action, struct gui_synclist *lists)
{
    int sel = gui_synclist_get_sel_pos(lists);
    int choice;
    MENUITEM_STRINGLIST(menu, ID2P(LANG_SOUND_PROFILES), NULL,
                        ID2P(LANG_SOUND_PROFILE_SAVE_HERE),
                        ID2P(LANG_RENAME), ID2P(LANG_DELETE));

    if (action != ACTION_STD_CONTEXT || sel < 1)
        return action;

    push_current_activity(ACTIVITY_CONTEXTMENU);
    choice = do_menu(&menu, NULL, NULL, false);
    if (get_current_activity() == ACTIVITY_CONTEXTMENU)
        pop_current_activity();

    switch (choice)
    {
        case MENU_ATTACHED_USB:
            return ACTION_STD_MENU;
        case 0:
            save(names[sel - 1], true);
            break;
        case 1:
            rename_profile(sel - 1);
            break;
        case 2:
            delete_profile(sel - 1);
            break;
    }

    read_profiles();
    gui_synclist_set_nb_items(lists, count + 1);
    gui_synclist_select_item(lists, current() >= 0 ? current() + 1
                                    : MIN(sel, count));
    gui_synclist_set_title(lists, str(LANG_SOUND_PROFILES), Icon_Audio);
    return ACTION_REDRAW;
}

int sound_profiles_screen(void)
{
    struct simplelist_info info;

    while (true)
    {
        read_profiles();
        simplelist_info_init(&info, str(LANG_SOUND_PROFILES), count + 1,
                             NULL);
        info.get_name = row_name;
        info.get_kind = row_kind;
        info.action_callback = row_action;
        info.title_icon = Icon_Audio;
        /* Open on the profile last loaded */
        info.selection = current() + 1;
        if (global_settings.talk_menu)
            info.speak_onshow = true;

        if (simplelist_show_list(&info))
            return MENU_ATTACHED_USB;
        if (info.selection < 0)
            return 0;
        if (info.selection == 0)
        {
            save_new();
            continue;
        }

        load(names[info.selection - 1]);
        return 0;
    }
}

/** Next Sound Profile **/

int sound_profile_next(void)
{
    read_profiles();
    if (count == 0)
    {
        splash(HZ, ID2P(LANG_SOUND_PROFILE_NONE));
        return 0;
    }

    load(names[(current() + 1) % count]);
    return 0;
}

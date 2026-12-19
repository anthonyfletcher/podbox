/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Picking a mood or a journey, and playing what it names.
 *
 * Two menus over one handler, the way the maintenance rows are done: every
 * row here is the same call with a different number, so a table is fewer
 * lines than the rows it replaces and the rows cannot drift apart.
 *
 * Reached from the playlist catalogue rather than a menu of its own -- a
 * playlist built from how the music sounds is still a playlist, so it is
 * offered where the saved ones are.
 ****************************************************************************/

#include <stdbool.h>
#include <limits.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "lang.h"
#include "widgets/menu.h"
#include "widgets/splash.h"
#include "settings/settings.h"
#include "database/sound_mix.h"
#include "database/sound_mood.h"
#include "playlist/mood_screen.h"
#include "playlist/mix_menu.h"
#include "playlist/stations.h"
#include "widgets/list.h"
#include "system/activity.h"
#include "root_menu.h"

/* Whether a mood playlist started, so the caller knows to leave for the
 * playing screen rather than stay in the browser. */
static bool mood_started;
/* Whether USB took over inside a row's hold menu: the caller unwinds to the
 * root, as it does for USB in the list itself */
static bool mood_usb;

/* The journeys offered. Any two moods make one mechanically; these are the
 * pairs that describe a way an evening actually goes. */
static const struct journey_def {
    int lang;
    uint8_t from;
    uint8_t to;
} journeys[] = {
    { LANG_JOURNEY_CALM_ENERGETIC,       MOOD_CALM,       MOOD_ENERGETIC  },
    { LANG_JOURNEY_DARK_BRIGHT,          MOOD_DARK,       MOOD_BRIGHT     },
    { LANG_JOURNEY_SPARSE_DENSE,         MOOD_SPARSE,     MOOD_DENSE      },
    { LANG_JOURNEY_SLOW_FAST,            MOOD_SLOW,       MOOD_FAST       },
    { LANG_JOURNEY_MELANCHOLY_UPLIFTING, MOOD_MELANCHOLY, MOOD_UPLIFTING  },
};

/* One report for both menus: what came back is a count or one of the reasons
 * it could not be built, and neither depends on which row was chosen. */
static int mood_report(int added)
{
    /* 1 is what MENU_FUNC_CHECK_RETVAL reads as "leave the menu": the
     * playlist is already playing, so there is nothing left to choose. */
    if (added > 0)
    {
        mood_started = true;
        return 1;
    }

    switch (added)
    {
        case SOUND_MIX_NO_INDEX:
            splash(HZ * 2, ID2P(LANG_SOUND_MIX_NO_INDEX));
            break;
        case SOUND_MIX_NO_DB:
            splash(HZ, ID2P(LANG_TAGCACHE_BUSY));
            break;
        case SOUND_MIX_NO_PLAYLIST:
            splash(HZ * 2, ID2P(LANG_SOUND_MIX_FAILED));
            break;
        case SOUND_MIX_CANCELLED:
            break;
        default:
            splash(HZ * 2, ID2P(LANG_SOUND_MIX_NONE));
            break;
    }

    return 0;
}

static int mood_run(void *param)
{
    splash(0, ID2P(LANG_WAIT));

    return mood_report(sound_mix_from_mood((intptr_t)param,
                                           global_settings.mix_length));
}

static int journey_run(void *param)
{
    const struct journey_def *j = &journeys[(intptr_t)param];

    splash(0, ID2P(LANG_WAIT));

    return mood_report(sound_mix_journey(j->from, j->to,
                                         global_settings.mix_length));
}

struct mood_choice
{
    int from;
    int to;
};

static int build_for_save(void *data, uint64_t *keys)
{
    static int32_t len_ms[SOUND_MIX_MAX];
    static uint32_t who[SOUND_MIX_MAX];
    const struct mood_choice *c = data;
    struct sound_mix_out out = {
        .excl = NULL, .n_excl = 0, .played_floor = LONG_MAX,
        .keys = keys, .len_ms = len_ms, .who = who,
    };

    return sound_mix_mood_keys(c->from, c->to, global_settings.mix_length,
                               &out);
}

static int hold_callback(int action, const struct menu_item_ex *this_item,
                         struct gui_synclist *this_list);

/* MENU_FUNC_CHECK_RETVAL, or the menu stays open over a playlist that has
 * already started. Icon_NOICON throughout: every row here is the same kind of
 * thing, so an icon column would be one glyph repeated. */
#define MOOD_ITEM(name, idx, lang)                                      \
    MENUITEM_FUNCTION_W_PARAM(name, MENU_FUNC_CHECK_RETVAL, ID2P(lang), \
                              mood_run, (void*)idx, NULL, Icon_NOICON)

MOOD_ITEM(mood_calm,       MOOD_CALM,       LANG_MOOD_CALM);
MOOD_ITEM(mood_energetic,  MOOD_ENERGETIC,  LANG_MOOD_ENERGETIC);
MOOD_ITEM(mood_dark,       MOOD_DARK,       LANG_MOOD_DARK);
MOOD_ITEM(mood_bright,     MOOD_BRIGHT,     LANG_MOOD_BRIGHT);
MOOD_ITEM(mood_warm,       MOOD_WARM,       LANG_MOOD_WARM);
MOOD_ITEM(mood_raw,        MOOD_RAW,        LANG_MOOD_RAW);
MOOD_ITEM(mood_lush,       MOOD_LUSH,       LANG_MOOD_LUSH);
MOOD_ITEM(mood_punchy,     MOOD_PUNCHY,     LANG_MOOD_PUNCHY);
MOOD_ITEM(mood_smooth,     MOOD_SMOOTH,     LANG_MOOD_SMOOTH);
MOOD_ITEM(mood_sparse,     MOOD_SPARSE,     LANG_MOOD_SPARSE);
MOOD_ITEM(mood_dense,      MOOD_DENSE,      LANG_MOOD_DENSE);
MOOD_ITEM(mood_hypnotic,   MOOD_HYPNOTIC,   LANG_MOOD_HYPNOTIC);
MOOD_ITEM(mood_slow,       MOOD_SLOW,       LANG_MOOD_SLOW);
MOOD_ITEM(mood_fast,       MOOD_FAST,       LANG_MOOD_FAST);
MOOD_ITEM(mood_melancholy, MOOD_MELANCHOLY, LANG_MOOD_MELANCHOLY);
MOOD_ITEM(mood_uplifting,  MOOD_UPLIFTING,  LANG_MOOD_UPLIFTING);

/* Both menus are layouts (settings/menu_layout.c), in their rows' order */
static const struct layout_row moods_rows[] = {
    { LAYOUT_KEY("calm"), LANG_MOOD_CALM, 0 },
    { LAYOUT_KEY("energetic"), LANG_MOOD_ENERGETIC, 0 },
    { LAYOUT_KEY("dark"), LANG_MOOD_DARK, 0 },
    { LAYOUT_KEY("bright"), LANG_MOOD_BRIGHT, 0 },
    { LAYOUT_KEY("warm"), LANG_MOOD_WARM, 0 },
    { LAYOUT_KEY("raw"), LANG_MOOD_RAW, 0 },
    { LAYOUT_KEY("lush"), LANG_MOOD_LUSH, 0 },
    { LAYOUT_KEY("punchy"), LANG_MOOD_PUNCHY, 0 },
    { LAYOUT_KEY("smooth"), LANG_MOOD_SMOOTH, 0 },
    { LAYOUT_KEY("sparse"), LANG_MOOD_SPARSE, 0 },
    { LAYOUT_KEY("dense"), LANG_MOOD_DENSE, 0 },
    { LAYOUT_KEY("hypnotic"), LANG_MOOD_HYPNOTIC, 0 },
    { LAYOUT_KEY("slow"), LANG_MOOD_SLOW, 0 },
    { LAYOUT_KEY("fast"), LANG_MOOD_FAST, 0 },
    { LAYOUT_KEY("melancholy"), LANG_MOOD_MELANCHOLY, 0 },
    { LAYOUT_KEY("uplifting"), LANG_MOOD_UPLIFTING, 0 },
};
static const struct layout_row journeys_rows[] = {
    { LAYOUT_KEY("calm-energy"), LANG_JOURNEY_CALM_ENERGETIC, 0 },
    { LAYOUT_KEY("dark-bright"), LANG_JOURNEY_DARK_BRIGHT, 0 },
    { LAYOUT_KEY("sparse-dense"), LANG_JOURNEY_SPARSE_DENSE, 0 },
    { LAYOUT_KEY("slow-fast"), LANG_JOURNEY_SLOW_FAST, 0 },
    { LAYOUT_KEY("sad-uplift"), LANG_JOURNEY_MELANCHOLY_UPLIFTING, 0 },
};

const struct menu_layout moods_layout = {
    moods_rows, ARRAYLEN(moods_rows), true, &global_settings.moods_layout,
    NULL, 0,
};
const struct menu_layout journeys_layout = {
    journeys_rows, ARRAYLEN(journeys_rows), true,
    &global_settings.journeys_layout, NULL, 0,
};

LAYOUT_CFG_HANDLERS(moods_layout, moods_layout)
LAYOUT_CFG_HANDLERS(journeys_layout, journeys_layout)

int moods_layout_editor(void)
{
    return layout_editor(&moods_layout, str(LANG_MOODS), NULL, NULL);
}

int journeys_layout_editor(void)
{
    return layout_editor(&journeys_layout, str(LANG_JOURNEYS), NULL, NULL);
}

MAKE_MENU(moods_menu, ID2P(LANG_MOODS), hold_callback, Icon_NOICON,
          &mood_calm, &mood_energetic, &mood_dark, &mood_bright,
          &mood_warm, &mood_raw, &mood_lush, &mood_punchy,
          &mood_smooth, &mood_sparse, &mood_dense, &mood_hypnotic,
          &mood_slow, &mood_fast, &mood_melancholy, &mood_uplifting);

#define JOURNEY_ITEM(name, idx, lang)                                   \
    MENUITEM_FUNCTION_W_PARAM(name, MENU_FUNC_CHECK_RETVAL, ID2P(lang), \
                              journey_run, (void*)idx, NULL, Icon_NOICON)

JOURNEY_ITEM(journey_0, 0, LANG_JOURNEY_CALM_ENERGETIC);
JOURNEY_ITEM(journey_1, 1, LANG_JOURNEY_DARK_BRIGHT);
JOURNEY_ITEM(journey_2, 2, LANG_JOURNEY_SPARSE_DENSE);
JOURNEY_ITEM(journey_3, 3, LANG_JOURNEY_SLOW_FAST);
JOURNEY_ITEM(journey_4, 4, LANG_JOURNEY_MELANCHOLY_UPLIFTING);

MAKE_MENU(journeys_menu, ID2P(LANG_JOURNEYS), hold_callback, Icon_NOICON,
          &journey_0, &journey_1, &journey_2, &journey_3, &journey_4);

/* Holding Select on a row: its menu, in place of the Explain every function
 * row would otherwise offer -- Move and Hide first, as on any laid-out menu.
 * A row's index in its menu is its mood's or journey's number. */
static int hold_callback(int action, const struct menu_item_ex *this_item,
                         struct gui_synclist *this_list)
{
    bool journey = this_item == &journeys_menu;
    const struct menu_layout *l = journey ? &journeys_layout : &moods_layout;
    struct mood_choice c;
    int n, lang, chosen;

    if (action != ACTION_STD_CONTEXT)
        return action;

    n = menu_selected_row(this_list);
    if (n < 0)
        return ACTION_NONE;
    if (journey)
    {
        c.from = journeys[n].from;
        c.to = journeys[n].to;
        lang = journeys[n].lang;
    }
    else
    {
        c.from = c.to = n;
        lang = sound_mood_name(n);
    }
    if (mix_menu_rows(str(lang), journey ? -1 : STATION_MOOD, (uint32_t)n,
                      global_settings.mood_playlist, build_for_save, &c,
                      &chosen))
    {
        /* Out the way MENU goes */
        mood_usb = true;
        return ACTION_STD_MENU;
    }
    if (chosen == MIX_MOVE)
        layout_carry_begin(l, n, gui_synclist_get_sel_pos(this_list));
    else if (chosen == MIX_HIDE)
    {
        layout_set_hidden(l, n, true);
        settings_save();
        menu_rows_changed();
    }
    gui_synclist_draw(this_list);
    return ACTION_NONE;
}

bool mood_screen_journey(int n, int *lang, int *from, int *to)
{
    if (n < 0 || n >= (int)ARRAYLEN(journeys))
        return false;

    *lang = journeys[n].lang;
    *from = journeys[n].from;
    *to = journeys[n].to;
    return true;
}

int mood_screen_pick(bool journey)
{
    int rc;

    mood_started = false;
    mood_usb = false;

    /* Its own activity, and not the catalogue's. A theme decides whether a
     * list has an icon column from the activity it is drawn under, so
     * inheriting the browser's gives every row here the browser's column --
     * a column of one repeated glyph beside sixteen names. Choosing one of a
     * list of options is what this is. */
    push_current_activity(ACTIVITY_OPTIONSELECT);

    rc = do_menu(journey ? &journeys_menu : &moods_menu, NULL, NULL, false);

    pop_current_activity();

    if (rc == MENU_ATTACHED_USB || mood_usb)
        return GO_TO_ROOT;
    return mood_started ? GO_TO_WPS : GO_TO_PREVIOUS;
}

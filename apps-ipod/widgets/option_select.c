/***************************************************************************
 * Original code from RockBox
 * was: apps/gui/option_select.c
 * Copyright (C) 2005 by Kevin Ferrare
 * Copyright (C) 2007 by Jonathan Gordon
 * GNU General Public License (version 2+)
 *
 * Edits one setting's value: renders it as text, or chooses it from a card
 * of its values over the screen it was opened from, speaks it, and applies
 * the result. The bridge between settings_list.c and the menu.
 ****************************************************************************/
#include <stdlib.h>
#include "string-extra.h"
#include "config.h"
#include "system.h"
#include "option_select.h"
#include "kernel.h"
#include "lang.h"
#include "speech/talk.h"
#include "settings/settings_list.h"
#include "sound.h"
#include "list.h"
#include "input/action.h"
#include "system/activity.h"
#include "system/app_util.h"
#include "system/format_time.h"
#include "system/shutdown.h"
#include "system/volume.h"
#include "choice_card.h"
#include "menu.h"
#include "screens/playback/quick_screen.h"

/* HASFLAG compares value to flags returns true if set, false otherwise */
#define HASFLAG(settings_list, flag) ((settings_list->flags & (flag)) == (flag))

static int selection_to_val(const struct settings_list *setting, int selection);
int option_value_as_int(const struct settings_list *setting)
{
    int type = (setting->flags & F_T_MASK);
    int temp = 0;
    if (type == F_T_BOOL)
        temp = *(bool*)setting->setting?1:0;
    else if (type == F_T_UINT || type == F_T_INT)
        temp = *(int*)setting->setting;
    return temp;
}

/* return an auto ranged time string, unit_idx specifies lowest or
   base index of the passed value -- flag F_TIME_SETTING calls this */
static const char *option_get_timestring(char *buf, int buf_len,
                                         int val, int unit_idx)
{
    return format_time_auto(buf, buf_len, val, unit_idx | UNIT_TRIM_ZERO, false);
}

/* these two vars are needed so arbitrary values can be added to the
   TABLE_SETTING settings if the F_ALLOW_ARBITRARY_VALS flag is set */
static int table_setting_oldval = 0, table_setting_array_position = 0;
const char *option_get_valuestring(const struct settings_list *setting,
                                   char *buffer, int buf_len,
                                   intptr_t temp_var)
{
    const char* str = buffer;
    if (HASFLAG(setting, F_BOOL_SETTING))
    {
        bool val = (bool)temp_var;
        strmemccpy(buffer, str(val? setting->bool_setting->lang_yes :
                                    setting->bool_setting->lang_no), buf_len);
    }
    else if ((HASFLAG(setting, F_INT_SETTING)) ||
              HASFLAG(setting, F_TABLE_SETTING))
    {
        const struct int_setting *int_info = setting->int_setting;
        const struct table_setting *tbl_info = setting->table_setting;
        int info_unit;
        const char *str_unit;
        const char* (*formatter)(char*, size_t, int, const char*);
        if (HASFLAG(setting, F_INT_SETTING))
        {
            formatter = int_info->formatter;
            info_unit = int_info->unit;
        }
        else
        {
            formatter = tbl_info->formatter;
            info_unit = tbl_info->unit;
        }

        bool is_time_setting = HASFLAG(setting, F_TIME_SETTING);
        if (is_time_setting)
            str = option_get_timestring(buffer, buf_len, (long)temp_var, info_unit);

        str_unit = unit_strings_core[info_unit];

        if (formatter)
            str = formatter(buffer, buf_len, (int)temp_var, str_unit);
        else if (!is_time_setting)
        {
            if (str_unit && str_unit[0])
                snprintf(buffer, buf_len, "%d %s", (int)temp_var, str_unit);
            else
                snprintf(buffer, buf_len, "%d", (int)temp_var);
        }
    }
    else if (HASFLAG(setting, F_T_SOUND))
    {
        format_sound_value(buffer, buf_len,
                           setting->sound_setting->setting,
                           temp_var);
    }
    else if (HASFLAG(setting, F_CHOICE_SETTING))
    {
        if (HASFLAG(setting, F_CHOICETALKS))
        {
            const struct choice_setting *info = setting->choice_setting;
            if (info->talks[(int)temp_var] < LANG_LAST_INDEX_IN_ARRAY)
            {
                strmemccpy(buffer, str(info->talks[(int)temp_var]), buf_len);
            }
            else
            {
                cfg_int_to_string(setting, (int)temp_var, buffer, buf_len);
            }
        }
        else
        {
            int value = (int)temp_var;
            char *val = P2STR(setting->choice_setting->desc[value]);
            strmemccpy(buffer, val, buf_len);
        }
    }
    return str;
}
void option_talk_value(const struct settings_list *setting, int value, bool enqueue)
{

    if (HASFLAG(setting, F_BOOL_SETTING))
    {
        bool val = (value==1);
        talk_id(val? setting->bool_setting->lang_yes :
                setting->bool_setting->lang_no, enqueue);
    }
    else if ((HASFLAG(setting, F_INT_SETTING)) ||
              HASFLAG(setting, F_TABLE_SETTING))
    {
        const struct int_setting *int_info = setting->int_setting;
        const struct table_setting *tbl_info = setting->table_setting;
        int unit;
        int32_t (*get_talk_id)(int, int);
        if (HASFLAG(setting, F_INT_SETTING))
        {
            unit = int_info->unit;
            get_talk_id = int_info->get_talk_id;
        }
        else
        {
            unit = tbl_info->unit;
            get_talk_id = tbl_info->get_talk_id;
        }
        if (get_talk_id && get_talk_id(value, unit) >= 0)
            talk_id(get_talk_id(value, unit), enqueue);
        else if (get_talk_id)
        {
            char buf[64];
            talk_text(option_get_valuestring(setting, buf, sizeof(buf),
                                             value), enqueue);
        }
        else if (HASFLAG(setting, F_TIME_SETTING))
            talk_time_intervals(value, unit, enqueue);
        else
            talk_value(value, unit, enqueue);
    }
    else if (HASFLAG(setting, F_T_SOUND))
    {
        int talkunit = UNIT_INT;
        int sound_setting = setting->sound_setting->setting;
        const char *unit = sound_unit(sound_setting);
        int decimals = sound_numdecimals(sound_setting);
        int phys = sound_val2phys(sound_setting, value);
        if (!strcmp(unit, "dB"))
            talkunit = UNIT_DB;
        else if (!strcmp(unit, "%"))
            talkunit = UNIT_PERCENT;
        else if (!strcmp(unit, "Hz"))
            talkunit = UNIT_HERTZ;
        talk_value_decimal(phys, talkunit, decimals, enqueue);
    }
    else if (HASFLAG(setting, F_CHOICE_SETTING))
    {
        if (HASFLAG(setting, F_CHOICETALKS))
        {
            talk_id(setting->choice_setting->talks[value], enqueue);
        }
        else if (P2ID(setting->choice_setting->desc[value]) >= 0)
        {
            talk_id(P2ID(setting->choice_setting->desc[value]), enqueue);
        }
        else
        {
            talk_text((const char *)setting->choice_setting->desc[value],
                      enqueue);
        }
    }
}

   /* only the quickscreen and recording trigger needs this */
void option_select_next_val(const struct settings_list *setting,
                            bool previous, bool apply)
{
    bool repeated = get_action_statuscode(NULL) & ACTION_REPEAT;

    int val = 0;
    int *value = setting->setting;
    if (HASFLAG(setting, F_BOOL_SETTING))
    {
        if (repeated)
            return;

        *(bool*)value = !*(bool*)value;
        if (apply && setting->bool_setting->option_callback)
            setting->bool_setting->option_callback(*(bool*)value);
        return;
    }
    else if (HASFLAG(setting, F_INT_SETTING))
    {
        struct int_setting *info = (struct int_setting *)setting->int_setting;
        bool neg_step = (info->step < 0);
        if (!previous)
        {
            val = *value + info->step;
            if (neg_step ? (val < info->max) : (val > info->max))
                val = repeated ? *value : info->min;
        }
        else
        {
            val = *value - info->step;
            if (neg_step ? (val > info->min) : (val < info->min))
                val = repeated ? *value : info->max;
        }
        *value = val;
        if (apply && info->option_callback)
            info->option_callback(val);
    }
    else if (HASFLAG(setting, F_T_SOUND))
    {
        int setting_id = setting->sound_setting->setting;
        int steps = sound_steps(setting_id);
        int min = sound_min(setting_id);
        int max = sound_max(setting_id);
        if (!previous)
        {
            val = *value + steps;
            if (val >= max)
                val = repeated ? *value :  min;
        }
        else
        {
            val = *value - steps;
            if (val < min)
                val = repeated ? *value : max;
        }
        *value = val;
        if (apply)
            sound_set(setting_id, val);
    }
    else if (HASFLAG(setting, F_CHOICE_SETTING))
    {
        struct choice_setting *info = (struct choice_setting *)setting->choice_setting;
        if (!previous)
        {
            val = *value + 1;
            if (val >= info->count)
                val = repeated ? *value :  0;
        }
        else
        {
            val = *value - 1;
            if (val < 0)
                val = repeated ? *value : info->count-1;
        }
        *value = val;
        if (apply && info->option_callback)
            info->option_callback(val);
    }
    else if (HASFLAG(setting, F_TABLE_SETTING))
    {
        const struct table_setting *tbl_info = setting->table_setting;
        int i, add;
        add = previous?tbl_info->count-1:1;
        for (i=0; i<tbl_info->count;i++)
        {
            if ((*value == tbl_info->values[i]) ||
                  (settings->flags&F_ALLOW_ARBITRARY_VALS &&
                    *value < tbl_info->values[i]))
            {
                int index = (i+add)%tbl_info->count;
                if (repeated && ((i == 0 && previous) || (!previous && i == tbl_info->count -1)))
                    val = *value;
                else
                    val = tbl_info->values[index];
                break;
            }
        }
        *value = val;
        if (apply && tbl_info->option_callback)
            tbl_info->option_callback(val);
    }
}

void option_select_apply(const struct settings_list *setting)
{
    int *value = setting->setting;

    if (HASFLAG(setting, F_BOOL_SETTING))
    {
        if (setting->bool_setting->option_callback)
            setting->bool_setting->option_callback(*(bool*)value);
    }
    else if (HASFLAG(setting, F_INT_SETTING))
    {
        if (setting->int_setting->option_callback)
            setting->int_setting->option_callback(*value);
    }
    else if (HASFLAG(setting, F_T_SOUND))
        sound_set(setting->sound_setting->setting, *value);
    else if (HASFLAG(setting, F_CHOICE_SETTING))
    {
        if (setting->choice_setting->option_callback)
            setting->choice_setting->option_callback(*value);
    }
    else if (HASFLAG(setting, F_TABLE_SETTING))
    {
        if (setting->table_setting->option_callback)
            setting->table_setting->option_callback(*value);
    }
}

static int selection_to_val(const struct settings_list *setting, int selection)
{
    /* rockbox: comment 'set but unused' variables
    int min = 0;
    */
    int max = 0, step = 1;
    if ((HASFLAG(setting, F_BOOL_SETTING)) ||
         HASFLAG(setting, F_CHOICE_SETTING))
    {
        return selection;
    }
    else if (HASFLAG(setting, F_TABLE_SETTING))
    {
        const struct table_setting *info = setting->table_setting;
        if (HASFLAG(setting, F_ALLOW_ARBITRARY_VALS) &&
            table_setting_array_position != -1    &&
            (selection >= table_setting_array_position))
        {
            if (selection == table_setting_array_position)
                return table_setting_oldval;
            return info->values[selection-1];
        }
        else
            return info->values[selection];
    }
    else if (HASFLAG(setting, F_T_SOUND))
    {
        int setting_id = setting->sound_setting->setting;
        if(global_settings.list_order == LIST_ORDER_DESCENDING)
        {
            step = sound_steps(setting_id);
            max = (setting_id == SOUND_VOLUME) ?
                global_settings.volume_limit : sound_max(setting_id);
            /* min = sound_min(setting_id); */
        }
        else
        {
            step = -sound_steps(setting_id);
            /* min = sound_max(setting_id); */
            max = sound_min(setting_id);
        }
    }
    else if (HASFLAG(setting, F_INT_SETTING))
    {
        const struct int_setting *info = setting->int_setting;
        if(global_settings.list_order == LIST_ORDER_DESCENDING)
        {
            /* min = info->min; */
            max = info->max;
            step = info->step;
        }
        else
        {
            max = info->min;
            /* min = info->max; */
            step = -info->step;
        }
    }
    return max- (selection * step);
}

/* wrapper to convert from int param to bool param in option_screen */
static void (*boolfunction)(bool);
static void bool_funcwrapper(int value)
{
    if (value)
        boolfunction(true);
    else
        boolfunction(false);
}

static void val_to_selection(const struct settings_list *setting, int oldvalue,
                             int *nb_items, int *selected,
                             void (**function)(int))
{
    int var_type = setting->flags&F_T_MASK;
    /* set the number of items and current selection */
    if (var_type == F_T_INT || var_type == F_T_UINT)
    {
        if (HASFLAG(setting, F_CHOICE_SETTING))
        {
            *nb_items = setting->choice_setting->count;
            *selected = oldvalue;
            *function = setting->choice_setting->option_callback;
        }
        else if (HASFLAG(setting, F_TABLE_SETTING))
        {
            const struct table_setting *info = setting->table_setting;
            int i;
            *nb_items = info->count;
            *selected = -1;
            table_setting_array_position = -1;
            for (i=0;*selected==-1 && i<*nb_items;i++)
            {
                if (HASFLAG(setting, F_ALLOW_ARBITRARY_VALS) &&
                    (oldvalue < info->values[i]))
                {
                    table_setting_oldval = oldvalue;
                    table_setting_array_position = i;
                    *selected = i;
                    (*nb_items)++;
                }
                else if (oldvalue == info->values[i])
                    *selected = i;
            }
            *function = info->option_callback;
        }
        else if (HASFLAG(setting, F_T_SOUND))
        {
            int setting_id = setting->sound_setting->setting;
            int steps = sound_steps(setting_id);
            int min = sound_min(setting_id);
            int max = (setting_id == SOUND_VOLUME) ?
                global_settings.volume_limit : sound_max(setting_id);
            *nb_items = (max-min)/steps + 1;
            if (global_settings.list_order == LIST_ORDER_DESCENDING)
                *selected = (max - oldvalue) / steps;
            else
                *selected = (oldvalue - min) / steps;
            *function = sound_get_fn(setting_id);
        }
        else
        {
            const struct int_setting *info = setting->int_setting;
            int min, max, step;
            max = info->max;
            min = info->min;
            step = info->step;
            *nb_items = (max-min)/step + 1;
            if(global_settings.list_order == LIST_ORDER_DESCENDING)
                *selected = (max - oldvalue) / step;
            else
                *selected = (oldvalue - min) / step;
            *function = info->option_callback;
        }
    }
    else if (var_type == F_T_BOOL)
    {
        *selected = oldvalue;
        *nb_items = 2;
        boolfunction = setting->bool_setting->option_callback;
        if (boolfunction)
            *function = bool_funcwrapper;
    }
}

/* ---- the chooser: a card of the setting's values ------------------------ */

struct option_pick
{
    const struct settings_list *setting;
    void (*function)(int);
    int *variable;
    int temp_var, oldvalue, var_type;
    bool use_temp_var, cb_on_select_only, cb_on_changed;
};

static void opt_callback(struct option_pick *o)
{
    if (o->cb_on_select_only || !o->function)
        return;
    if (o->cb_on_changed && *o->variable == o->oldvalue)
        return;
    o->function(*o->variable);
    /* if the volume is changing we need to let the skins know */
    if (o->function == sound_get_fn(SOUND_VOLUME))
        global_status.last_volume_change = current_tick;
}

/* Where a bool that is not on a temp var is kept: written on every change */
static void opt_store_bool(struct option_pick *o)
{
    if (o->var_type == F_T_BOOL && !o->use_temp_var)
        *(bool*)o->setting->setting = (*o->variable == 1);
}

static const char *opt_name(int item, void *data, char *buf, int len)
{
    struct option_pick *o = data;

    return option_get_valuestring(o->setting, buf, len,
                                  selection_to_val(o->setting, item));
}

/* Applied as the cursor moves, so the change is heard or seen as it is made */
static void opt_moved(int item, void *data)
{
    struct option_pick *o = data;

    *o->variable = selection_to_val(o->setting, item);
    opt_store_bool(o);
    opt_callback(o);
}

static bool opt_action(int action, int *item, void *data)
{
    struct option_pick *o = data;
    int count;

    switch (action)
    {
        case ACTION_STD_CONTEXT:
            /* reset setting to default */
            reset_setting(o->setting, o->variable);
            val_to_selection(o->setting, *o->variable, &count, item,
                             &o->function);
            opt_store_bool(o);
            opt_callback(o);
            return true;

        case ACTION_LIST_VOLUP:
        case ACTION_LIST_VOLDOWN:
            /* A remote's volume moved global_status.volume; the Volume
             * setting's card follows it, and Cancel is not to undo it */
            if (o->function != sound_get_fn(SOUND_VOLUME))
                return false;
            adjust_volume(action == ACTION_LIST_VOLUP ? 1 : -1);
            *o->variable = o->oldvalue = *(int*)o->setting->setting;
            val_to_selection(o->setting, *o->variable, &count, item,
                             &o->function);
            return true;
    }
    return false;
}

static void opt_speak(int item, void *data)
{
    struct option_pick *o = data;

    option_talk_value(o->setting, selection_to_val(o->setting, item), false);
}

bool option_screen(const struct settings_list *setting,
                   struct viewport parent[NB_SCREENS],
                   bool use_temp_var, const unsigned char* option_title)
{
    static const struct choice_card_ops ops = {
        .name   = opt_name,
        .moved  = opt_moved,
        .action = opt_action,
        .speak  = opt_speak,
    };
    struct option_pick o;
    const char *title = NULL;
    int nb_items = 0, selected = 0, res;

    (void)parent;   /* the card is centred on the screen, as every dialog */

    o.setting = setting;
    o.var_type = setting->flags&F_T_MASK;
    o.use_temp_var = use_temp_var;
    o.cb_on_select_only = HASFLAG(setting, F_CB_ON_SELECT_ONLY);
    o.cb_on_changed = HASFLAG(setting, F_CB_ONLY_IF_CHANGED);
    o.function = NULL;
    if (o.var_type == F_T_INT || o.var_type == F_T_UINT)
    {
        o.variable = use_temp_var ? &o.temp_var : (int*)setting->setting;
        o.temp_var = o.oldvalue = *(int*)setting->setting;
    }
    else if (o.var_type == F_T_BOOL)
    {
        /* bools always use the temp variable; if use_temp_var is false it
         * is copied to setting->setting on every change */
        o.variable = &o.temp_var;
        o.temp_var = o.oldvalue = *(bool*)setting->setting ? 1 : 0;
    }
    else
        return false; /* only int/bools can go here */

    val_to_selection(setting, o.oldvalue, &nb_items, &selected, &o.function);

    if (setting->lang_id == -1)
        title = setting_get_cfgvals(setting);
    if (!title)
        title = P2STR(option_title);
    /* A scroll setting's title comes repeated so that it scrolls, which a
     * dialog's status bar does not: the card is headed by the name once */
    if (HASFLAG(setting, F_PADTITLE) && setting->lang_id != -1)
        title = str(setting->lang_id);

    res = choice_card_run(title, nb_items, selected,
                          !HASFLAG(setting, F_NO_WRAP) &&
                          global_settings.list_wraparound,
                          HASFLAG(setting, F_THEMESETTING), &ops, &o);
    if (res >= 0)
    {
        /* store now if it used a temp var */
        if (use_temp_var)
        {
            if (o.var_type == F_T_BOOL)
                *(bool*)setting->setting = (*o.variable == 1);
            else
                *(int*)setting->setting = *o.variable;
        }
        settings_save();
        o.cb_on_select_only = false;
        opt_callback(&o);
    }
    else if (*o.variable != o.oldvalue)
    {
        /* setting canceled, or a computer connected: restore old value */
        *o.variable = o.oldvalue;
        opt_store_bool(&o);
        opt_callback(&o);
        /* the connection's flush may have saved the value turned to */
        if (res == CHOICE_USB && !use_temp_var)
            settings_save();
    }

    /* A value the user moved here is a tweak. If it describes the look, it
     * belongs in the current theme's overlay so the next theme load does not
     * silently discard it; the mark ignores everything else. Compared against
     * the setting rather than `variable`, which for a temp-var setting is not
     * where the committed value ends up. */
    if (o.var_type == F_T_BOOL
        ? (*(bool*)setting->setting ? 1 : 0) != o.oldvalue
        : *(int*)setting->setting != o.oldvalue)
        settings_mark_user_tweak(setting);

    return res == CHOICE_USB;
}

int get_setting_info_for_bar(const struct settings_list *setting, int offset, int *count, int *val)
{
    int var_type = setting->flags&F_T_MASK;
    void (*function)(int) = NULL;
    int oldvalue;

    if (var_type == F_T_INT || var_type == F_T_UINT)
    {
        if (!(setting->flags&F_EQSETTING) || offset > 2)
            offset = 0;
        oldvalue = ((int*)setting->setting)[offset];
    }
    else if (var_type == F_T_BOOL)
    {
        oldvalue = *(bool*)setting->setting?1:0;
    }
    else
    {
        *val = 0;
        *count = 1;
        return false; /* only int/bools can go here */
    }

    val_to_selection(setting, oldvalue, count, val, &function);
    return true;
}

/* Whether a value reads as a number on screen: "5 min", "-6 dB", not "Off".
 * A sound value that is not negative starts with a space in place of a
 * sign. */
static bool option_value_is_number(const struct settings_list *setting,
                                   int value)
{
    char buf[64];
    const char *s = option_get_valuestring(setting, buf, sizeof(buf), value);

    while (*s == ' ')
        s++;
    if (*s == '-' || *s == '+')
        s++;
    return *s >= '0' && *s <= '9';
}

/* Whether a setting's current value is a number. A choice of numbers is a
 * STRINGCHOICE; a plain choice names its options, even ones that start with a
 * digit, such as 12 Hour Clock. */
static bool option_is_number(const struct settings_list *setting)
{
    if (HASFLAG(setting, F_T_SOUND))
        return true;
    if (HASFLAG(setting, F_INT_SETTING) || HASFLAG(setting, F_TABLE_SETTING) ||
        (HASFLAG(setting, F_CHOICE_SETTING) && HASFLAG(setting, F_CHOICETALKS)))
        return option_value_is_number(setting, option_value_as_int(setting));
    return false;
}

/* Where a number setting's value sits between its least and greatest, 0 to
 * 100, or -1 while the value is a word (Off, Auto) or the setting is not a
 * number. A word takes its place in the count like any other value. A setting
 * picked from a list counts by its place in the list, so every step moves it
 * the same distance. */
int option_value_position(const struct settings_list *setting)
{
    int count, val;

    if (!option_is_number(setting))
        return -1;
    if (!get_setting_info_for_bar(setting, 0, &count, &val) || val < 0)
        return -1;
    if (count < 2)
        return 0;
    /* A list keeps its own order; a range follows List Order. */
    if ((HASFLAG(setting, F_INT_SETTING) || HASFLAG(setting, F_T_SOUND)) &&
        global_settings.list_order == LIST_ORDER_DESCENDING)
        val = count - 1 - val;
    return val * 100 / (count - 1);
}


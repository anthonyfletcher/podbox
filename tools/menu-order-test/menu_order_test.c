/***************************************************************************
 * Host test of the menu order seam (menu_order.c): load, write, compare,
 * and the m6 descriptor tables: names, keys, bounds, apply and round-trip.
 *
 * Built and run by tools/menu-order-test/run.sh; no firmware headers.
 ****************************************************************************/

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "menu_order.h"
#include "menu_order_tables.h"

static int failures;

#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond))                                                    \
        {                                                               \
            fprintf(stderr, "%s:%d: check failed: %s\n",                 \
                    __FILE__, __LINE__, #cond);                          \
            failures++;                                                 \
        }                                                               \
    } while (0)

/* Four rows, keys in default order: alpha, bravo, charlie, delta. */
static const char *const keys[] = {"alpha", "bravo", "charlie", "delta", NULL};
static const unsigned char dflt[] = {0, 1, 2, 3};
static unsigned char order[4];
static struct menu_order desc = {keys, dflt, order, 4,
                                 NULL, 0, NULL, 0, NULL, false};

/* The two editors' scopes in one config text. The root line is opaque here:
 * the cases only prove it reads back byte-identical while the other line is
 * edited. */
static const char *const root_keys[] = {"music", "files", "settings",
                                        "bookmarks", NULL};
static const unsigned char root_dflt[] = {0, 1, 2, 3};
static unsigned char root_order[4];
static struct menu_order root_desc = {root_keys, root_dflt, root_order, 4,
                                      NULL, 0, NULL, 0, NULL, false};

/* The nine Settings-tree keys as config.cfg persists them
 * (screens/main_menu.c), in their default order. */
static const char *const settings_keys[] = {
    "search", "sound", "playback", "library", "appearance",
    "power", "system", "settingsmode", "changed", NULL,
};
static const unsigned char settings_dflt[] = {0, 1, 2, 3, 4, 5, 6, 7, 8};
static unsigned char settings_order[9];
static struct menu_order settings_desc = {
    settings_keys, settings_dflt, settings_order, 9,
    NULL, 0, NULL, 0, NULL, false
};

/* The value of the "key: " line in cfg, copied into out; false when the line
 * is absent. */
static bool cfg_value(const char *cfg, const char *key, char *out,
                      size_t out_len)
{
    const char *line = strstr(cfg, key);
    const char *end;
    size_t len;

    if (!line)
        return false;
    line += strlen(key);
    end = strchr(line, '\n');
    len = end ? (size_t)(end - line) : strlen(line);
    if (len >= out_len)
        len = out_len - 1;
    memcpy(out, line, len);
    out[len] = '\0';
    return true;
}

static void reset(void)
{
    memset(order, 0xA5, sizeof order);
    menu_order_set_default(&desc);
}

static void test_set_default(void)
{
    memset(order, 0xA5, sizeof order);
    menu_order_set_default(&desc);
    CHECK(!menu_order_is_changed(&desc));
    CHECK(order[0] == 0 && order[1] == 1 && order[2] == 2 && order[3] == 3);
}

static void test_round_trip(void)
{
    char value[] = "charlie, alpha, delta, bravo";
    char buf[64];
    char *end;

    reset();
    menu_order_load(&desc, value);
    CHECK(order[0] == 2 && order[1] == 0 && order[2] == 3 && order[3] == 1);
    CHECK(menu_order_is_changed(&desc));
    end = menu_order_write(&desc, buf, sizeof buf);
    CHECK(strcmp(buf, "charlie, alpha, delta, bravo") == 0);
    CHECK(end == buf + strlen(buf));
}

static void test_dash_and_empty_restore_default(void)
{
    char some[] = "delta, bravo";
    char dash[] = "-";
    char empty[] = "";

    reset();
    menu_order_load(&desc, some);
    CHECK(menu_order_is_changed(&desc));
    menu_order_load(&desc, dash);
    CHECK(!menu_order_is_changed(&desc));
    menu_order_load(&desc, some);
    menu_order_load(&desc, empty);
    CHECK(!menu_order_is_changed(&desc));
}

static void test_unknown_and_duplicate_keys(void)
{
    char value[] = "zulu, bravo, bravo, alpha, bravo";

    reset();
    menu_order_load(&desc, value);
    /* The first bravo wins, the repeats and the unknown key are dropped, and
     * the rows the string does not name follow in default order. */
    CHECK(order[0] == 1 && order[1] == 0 && order[2] == 2 && order[3] == 3);
}

static void test_absent_rows_follow_in_default_order(void)
{
    char value[] = "delta";

    reset();
    menu_order_load(&desc, value);
    CHECK(order[0] == 3 && order[1] == 0 && order[2] == 1 && order[3] == 2);
}

static void test_write_truncation_degrades(void)
{
    char value[] = "delta, charlie, bravo, alpha";
    char small[9];
    char *end;

    reset();
    menu_order_load(&desc, value);
    end = menu_order_write(&desc, small, sizeof small);
    CHECK(strcmp(small, "delta") == 0);
    CHECK(end == small + strlen(small));
    /* Read back: the written prefix keeps its rows, the rest fall back to
     * their default placement. */
    menu_order_load(&desc, small);
    CHECK(order[0] == 3 && order[1] == 0 && order[2] == 1 && order[3] == 2);
}

static void test_write_stays_inside_buf_len(void)
{
    char buf[10];

    reset();
    memset(buf, 'X', sizeof buf);
    menu_order_write(&desc, buf, 6);
    CHECK(strcmp(buf, "alpha") == 0);
    CHECK(buf[6] == 'X' && buf[7] == 'X' && buf[8] == 'X' && buf[9] == 'X');
}

static void test_long_garbage_never_passes_order(void)
{
    static char garbage[4096];
    /* Canaries around the four-entry order: a write past order[count] lands
     * on them. */
    unsigned char guarded[6] = {0xAA, 0, 0, 0, 0, 0xBB};
    struct menu_order g = {keys, dflt, &guarded[1], 4,
                           NULL, 0, NULL, 0, NULL, false};
    int i, j;

    for (i = 0; i < 200; i++)
        memcpy(&garbage[i * 6], "junk, ", 6);
    strcpy(&garbage[200 * 6], "charlie");

    menu_order_load(&g, garbage);
    CHECK(guarded[0] == 0xAA);
    CHECK(guarded[5] == 0xBB);
    for (i = 0; i < 4; i++)
        CHECK(guarded[1 + i] < 4);
    for (i = 0; i < 4; i++)
        for (j = i + 1; j < 4; j++)
            CHECK(guarded[1 + i] != guarded[1 + j]);
    /* charlie is the only row named, so it leads. */
    CHECK(guarded[1] == 2);
}

/* Both order lines in one config text: each editor writes and reads back only
 * its own line, and the root line is byte-identical after the Settings line is
 * edited. */
static void test_two_order_lines_round_trip_independently(void)
{
    char cfg[512];
    char root_value[64], settings_value[128];
    char root_in[64], settings_in[128];
    char root_out[64], settings_out[128];
    char reordered[] = "settingsmode, changed, search, sound, playback, "
                       "library, appearance, power, system";
    unsigned char root_saved[4];

    menu_order_set_default(&root_desc);
    menu_order_set_default(&settings_desc);

    strcpy(cfg,
           "root menu order: bookmarks, music, settings, files\n"
           "settings menu order: changed, search, sound, playback, "
           "library, appearance, power, system, settingsmode\n");

    CHECK(cfg_value(cfg, "root menu order: ", root_value, sizeof root_value));
    CHECK(cfg_value(cfg, "settings menu order: ", settings_value,
                    sizeof settings_value));

    /* menu_order_load() splits its argument in place: load a copy and keep
     * the text both lines are compared against. */
    strcpy(root_in, root_value);
    strcpy(settings_in, settings_value);
    menu_order_load(&root_desc, root_in);
    menu_order_load(&settings_desc, settings_in);
    menu_order_write(&root_desc, root_out, sizeof root_out);
    menu_order_write(&settings_desc, settings_out, sizeof settings_out);

    /* Written back exactly as read: neither editor renames a key. */
    CHECK(strcmp(root_out, root_value) == 0);
    CHECK(strcmp(settings_out, settings_value) == 0);
    memcpy(root_saved, root_order, sizeof root_saved);

    /* Reorder only the Settings line, rebuild the text and read both back. */
    menu_order_load(&settings_desc, reordered);
    menu_order_write(&settings_desc, settings_value, sizeof settings_value);
    snprintf(cfg, sizeof cfg,
             "root menu order: %s\nsettings menu order: %s\n",
             root_out, settings_value);
    CHECK(cfg_value(cfg, "root menu order: ", root_in, sizeof root_in));
    CHECK(cfg_value(cfg, "settings menu order: ", settings_in,
                    sizeof settings_in));
    menu_order_load(&root_desc, root_in);
    menu_order_load(&settings_desc, settings_in);

    CHECK(memcmp(root_order, root_saved, sizeof root_saved) == 0);
    CHECK(settings_order[0] == 7 && settings_order[1] == 8
          && settings_order[2] == 0 && settings_order[8] == 6);
}

/* m2-03: a settings line truncated at the writer's bound reads back as the
 * written prefix plus default placement, and the root line stays untouched. */
static void test_truncated_settings_line_degrades(void)
{
    char small[31];
    char cfg[512];
    char root_src[] = "bookmarks, music, settings, files";
    char root_value[64], settings_value[64];
    char root_out[64];
    unsigned char root_saved[4];

    menu_order_set_default(&root_desc);
    menu_order_set_default(&settings_desc);
    menu_order_load(&root_desc, root_src);
    menu_order_write(&root_desc, root_out, sizeof root_out);
    CHECK(strcmp(root_out, "bookmarks, music, settings, files") == 0);
    memcpy(root_saved, root_order, sizeof root_saved);

    /* Room for "search, sound, playback": "library" does not fit whole. */
    menu_order_write(&settings_desc, small, sizeof small);
    CHECK(strcmp(small, "search, sound, playback") == 0);

    snprintf(cfg, sizeof cfg,
             "root menu order: %s\nsettings menu order: %s\n",
             root_out, small);
    CHECK(cfg_value(cfg, "settings menu order: ", settings_value,
                    sizeof settings_value));
    CHECK(cfg_value(cfg, "root menu order: ", root_value, sizeof root_value));
    CHECK(strcmp(root_value, "bookmarks, music, settings, files") == 0);

    /* The truncated line reads back as its prefix plus default placement, and
     * the root rows keep their keys and order. */
    menu_order_load(&settings_desc, settings_value);
    menu_order_load(&root_desc, root_value);

    CHECK(settings_order[0] == 0 && settings_order[1] == 1
          && settings_order[2] == 2 && settings_order[3] == 3
          && settings_order[8] == 8);
    CHECK(memcmp(root_order, root_saved, sizeof root_saved) == 0);
}

/* Save, restart, confirm: the nine rows come back in the edited order. */
static void test_settings_reorder_round_trip(void)
{
    static const unsigned char reversed[] = {8, 7, 6, 5, 4, 3, 2, 1, 0};
    char buf[128];
    int i;

    menu_order_set_default(&settings_desc);
    for (i = 0; i < 9; i++)
        settings_order[i] = reversed[i];
    CHECK(menu_order_is_changed(&settings_desc));
    menu_order_write(&settings_desc, buf, sizeof buf);
    CHECK(strcmp(buf, "changed, settingsmode, system, power, appearance, "
                      "library, playback, sound, search") == 0);

    menu_order_set_default(&settings_desc);
    menu_order_load(&settings_desc, buf);
    for (i = 0; i < 9; i++)
        CHECK(settings_order[i] == reversed[i]);
    CHECK(menu_order_is_changed(&settings_desc));
}

/* ---- m6: the real descriptor tables ------------------------------------ */

/* The live row array every descriptor is bound to in the host test: enough
 * for the widest menu, whatever one row's size is. */
static const void *live_rows[MENU_ORDER_ROWS_MAX];

static unsigned key_count(const struct menu_order *desc)
{
    unsigned n = 0;

    while (n < MENU_ORDER_ROWS_MAX && desc->keys[n])
        n++;
    return n;
}

static int key_index_of(const struct menu_order *desc, const char *key)
{
    size_t len = strlen(key);
    unsigned i;

    for (i = 0; i < desc->count; i++)
        if (strlen(desc->keys[i]) == len
            && strncmp(desc->keys[i], key, len) == 0)
            return (int)i;
    return -1;
}

/* One key per row, unique, lowercase a-z 0-9 -, at most 12 characters. */
static void check_keys(const struct menu_order *desc)
{
    unsigned i, j;

    CHECK(desc->keys != NULL);
    CHECK(desc->keys[desc->count] == NULL);
    CHECK(key_count(desc) == desc->count);
    for (i = 0; i < desc->count; i++)
    {
        const char *key = desc->keys[i];
        size_t len = strlen(key);

        CHECK(len > 0 && len < MENU_ORDER_KEY_MAX);
        for (j = 0; j < len; j++)
            CHECK((key[j] >= 'a' && key[j] <= 'z')
                  || (key[j] >= '0' && key[j] <= '9') || key[j] == '-');
        for (j = i + 1; j < desc->count; j++)
            CHECK(strcmp(key, desc->keys[j]) != 0);
    }
}

/* The worst-case cfg line of this menu fits the line buffer. */
static void check_line_bound(const struct menu_order *desc)
{
    CHECK(strlen(desc->name) + 2
          + desc->count * (MENU_ORDER_KEY_MAX - 1 + 2) <= MENU_ORDER_LINE_MAX);
}

/* A rotated order writes and reads back unchanged. */
static void check_round_trip(struct menu_order *desc)
{
    char buf[MENU_ORDER_LINE_MAX];
    char copy[MENU_ORDER_LINE_MAX];
    unsigned i;

    menu_order_set_default(desc);
    for (i = 0; i < desc->count; i++)
        desc->order[i] = (unsigned char)((i + 1) % desc->count);
    menu_order_write(desc, buf, sizeof buf);
    CHECK(strlen(buf) + 1 <= MENU_ORDER_LINE_MAX);
    strcpy(copy, buf);
    menu_order_set_default(desc);
    menu_order_load(desc, copy);
    for (i = 0; i < desc->count; i++)
        CHECK(desc->order[i] == (unsigned char)((i + 1) % desc->count));
}

/* A line cut short keeps its prefix and puts the rest back in default order:
 * a permutation, never a crash and never a renumbering. */
static void check_truncation(struct menu_order *desc)
{
    char small[14];
    char copy[14];
    unsigned char expected[MENU_ORDER_ROWS_MAX];
    unsigned placed = 0, i;
    char *tok, *save;

    if (desc->count == 0)
        return; /* a menu whose rows are all conditional, none here */
    menu_order_set_default(desc);
    for (i = 0; i < desc->count; i++)
        desc->order[i] = (unsigned char)((i + 1) % desc->count);
    menu_order_write(desc, small, sizeof small);
    CHECK(small[0] != '\0');
    strcpy(copy, small);
    for (tok = strtok_r(copy, ",", &save); tok;
         tok = strtok_r(NULL, ",", &save))
    {
        int idx;

        while (*tok == ' ')
            tok++;
        idx = key_index_of(desc, tok);
        CHECK(idx >= 0);
        expected[placed++] = (unsigned char)idx;
    }
    for (i = 0; i < desc->count && placed < desc->count; i++)
    {
        unsigned j;
        bool seen = false;

        for (j = 0; j < placed; j++)
            if (expected[j] == i)
                seen = true;
        if (!seen)
            expected[placed++] = (unsigned char)i;
    }
    strcpy(copy, small);
    menu_order_load(desc, copy);
    for (i = 0; i < desc->count; i++)
        CHECK(desc->order[i] == expected[i]);
}

/* The bound rows follow order[], and applying twice changes nothing. */
static void check_apply(struct menu_order *desc)
{
    static const void *before[MENU_ORDER_ROWS_MAX];
    unsigned i;

    for (i = 0; i < desc->count; i++)
        live_rows[i] = before[i] = (const void *)(uintptr_t)(i + 1);
    menu_order_set_default(desc);
    for (i = 0; i < desc->count; i++)
        desc->order[i] = (unsigned char)((i + 1) % desc->count);
    menu_order_apply(desc);
    for (i = 0; i < desc->count; i++)
        CHECK(live_rows[i] == before[desc->order[i]]);
    menu_order_apply(desc);
    for (i = 0; i < desc->count; i++)
        CHECK(live_rows[i] == before[desc->order[i]]);

    /* Load Default puts the rows back, from the carried order. */
    menu_order_cfg_set_default(desc);
    for (i = 0; i < desc->count; i++)
        CHECK(live_rows[i] == before[i]);
}

static void check_table(const struct menu_order *const *table,
                        unsigned table_count,
                        const char *prefix)
{
    unsigned i;

    CHECK(table_count > 0 && table_count <= MENU_ORDER_MAX_DESCRIPTORS);
    for (i = 0; i < table_count; i++)
    {
        struct menu_order *desc = (struct menu_order *)table[i];
        unsigned j;

        CHECK(desc->name != NULL);
        CHECK(strlen(desc->name) < MENU_ORDER_NAME_MAX);
        CHECK(strncmp(desc->name, prefix, strlen(prefix)) == 0);
        CHECK(desc->dflt == NULL);  /* m6 default order is the source order */
        CHECK(desc->order != NULL && desc->applied != NULL);
        CHECK(desc->rows == NULL);  /* nothing binds before the firmware does */
        for (j = 0; j < table_count; j++)
            if (j != i)
                CHECK(strcmp(desc->name, table[j]->name) != 0);

        menu_order_bind(desc, live_rows, sizeof live_rows[0]);
        CHECK(desc->rows == live_rows);
        CHECK(menu_order_of(live_rows) == desc);
        check_keys(desc);
        check_line_bound(desc);
        check_round_trip(desc);
        check_truncation(desc);
        check_apply(desc);
        CHECK(desc->flags == 0
              || desc->flags == MENU_ORDER_F_DEFAULT);
    }
}

static void test_real_tables(void)
{
    check_table(menu_order_tables_settings,
                menu_order_tables_settings_count, "menu order settings ");
    check_table(menu_order_tables_context,
                menu_order_tables_context_count, "menu order context ");
    /* The tables' descriptors and the legacy three fit the registry. */
    CHECK(menu_order_tables_settings_count + menu_order_tables_context_count
          + 3 <= MENU_ORDER_MAX_DESCRIPTORS);

    /* A Load Default descriptor is a Settings one, and only those. */
    {
        unsigned i;

        for (i = 0; i < menu_order_tables_context_count; i++)
            CHECK(menu_order_tables_context[i]->flags == 0);
    }
}

/* ---- m6-01: the 8 per-kind item row tables ------------------------------ */

/* One kind's descriptor over a local copy of its table: the display array
 * holds one pointer per default row, the source copy never moves, and a
 * hide bit names a default index wherever the saved order puts that row. */
static void check_kind_table(struct menu_order *desc, const char *kind_name)
{
    static const void *kind_default[MENU_ORDER_ROWS_MAX];
    static const void *kind_display[MENU_ORDER_ROWS_MAX];
    char rotated[MENU_ORDER_LINE_MAX];
    unsigned count, i;
    unsigned hide_default = 1, hide_pos = 0;

    count = key_count(desc);
    CHECK(count > 2);
    for (i = 0; i < count; i++)
        kind_default[i] = kind_display[i] = (const void *)(uintptr_t)(i + 1);

    menu_order_bind(desc, kind_display, sizeof(kind_display[0]));
    CHECK(menu_order_of(kind_display) == desc);
    printf("m6-01: kind %s binds\n", kind_name);

    /* A saved order: the keys rotated, the last key first. */
    rotated[0] = '\0';
    for (i = 0; i < count; i++)
    {
        if (i)
            strcat(rotated, ", ");
        strcat(rotated, desc->keys[(i + count - 1) % count]);
    }
    CHECK(strlen(rotated) < sizeof rotated);
    menu_order_load(desc, rotated);
    menu_order_apply(desc);
    for (i = 0; i < count; i++)
    {
        CHECK(desc->order[i]
              == (unsigned char)(i == 0 ? count - 1 : i - 1));
        CHECK(kind_display[i]
              == kind_default[menu_order_default_index(desc, i)]);
        CHECK(kind_default[i] == (const void *)(uintptr_t)(i + 1));
    }
    printf("m6-01: kind %s apply permutes display, source unpermuted\n",
           kind_name);

    /* The shared build helper reaches the same display from the source. */
    memcpy((void *)kind_display, kind_default, count * sizeof(void *));
    menu_order_build_display(desc, kind_default);
    for (i = 0; i < count; i++)
        CHECK(kind_display[i]
              == kind_default[menu_order_default_index(desc, i)]);

    /* Hide a default index: the row hidden sits where the order put it,
     * and the row now in its old display position is not hidden by it. */
    for (i = 0; i < count; i++)
        if (menu_order_default_index(desc, i) == hide_default)
            hide_pos = i;
    CHECK(hide_pos != hide_default);
    CHECK(kind_display[hide_pos]
          == kind_default[menu_order_default_index(desc, hide_pos)]);
    CHECK(menu_order_default_index(desc, hide_default) != hide_default);
    CHECK(!((1u << hide_default)
            & (1u << menu_order_default_index(desc, hide_default))));
    printf("m6-01: kind %s hide keyed by default index\n", kind_name);
}

static void test_kind_tables(void)
{
    check_kind_table(&menu_order_context_now_playing_rows,
                     "now-playing-rows");
    check_kind_table(&menu_order_context_track_rows, "track-rows");
    check_kind_table(&menu_order_context_album_rows, "album-rows");
    check_kind_table(&menu_order_context_artist_rows, "artist-rows");
    check_kind_table(&menu_order_context_folder_rows, "folder-rows");
    check_kind_table(&menu_order_context_audiobook_rows, "audiobook-rows");
    check_kind_table(&menu_order_context_podcast_rows, "podcast-rows");
    check_kind_table(&menu_order_context_book_rows, "book-rows");
}

/* ---- m8: the hide codec over a key table -------------------------------- */

static unsigned hidden_bits(const unsigned char *hidden, unsigned count)
{
    unsigned n = 0, i;

    for (i = 0; i < count; i++)
        if (hidden[i])
            n++;
    return n;
}

static void test_hide_round_trip(void)
{
    unsigned char hidden[4] = {0, 1, 0, 1};
    unsigned char back[4] = {1, 1, 1, 1};
    char buf[64];
    char *end;

    CHECK(menu_order_hide_is_changed(4, hidden));
    end = menu_order_hide_write(keys, 4, hidden, buf, sizeof buf);
    CHECK(strcmp(buf, "bravo, delta") == 0);
    CHECK(end == buf + strlen(buf));

    menu_order_hide_parse(keys, 4, buf, back);
    CHECK(memcmp(back, hidden, sizeof hidden) == 0);

    menu_order_hide_clear(4, back);
    CHECK(!menu_order_hide_is_changed(4, back));
    menu_order_hide_write(keys, 4, back, buf, sizeof buf);
    CHECK(buf[0] == '\0');
    printf("m8-p1: hide codec round-trips\n");
}

static void test_hide_dash_empty_unknown_duplicate(void)
{
    unsigned char hidden[4] = {1, 1, 1, 1};
    char dash[] = "-";
    char empty[] = "";
    char value[] = "zulu, bravo, bravo, alpha, bravo, ,";

    menu_order_hide_parse(keys, 4, dash, hidden);
    CHECK(hidden_bits(hidden, 4) == 0);
    hidden[0] = 1;
    menu_order_hide_parse(keys, 4, empty, hidden);
    CHECK(hidden_bits(hidden, 4) == 0);

    /* Unknown keys and repeats are ignored; the named rows are hidden. */
    menu_order_hide_parse(keys, 4, value, hidden);
    CHECK(hidden[0] && hidden[1] && !hidden[2] && !hidden[3]);
    CHECK(hidden_bits(hidden, 4) == 2);
}

static void test_hide_write_truncation_degrades(void)
{
    unsigned char hidden[4] = {0, 1, 0, 1};
    unsigned char back[4];
    char small[9];
    char buf[10];

    /* "bravo" fits whole; ", delta" does not, and the cut key reads back
     * shown, never half-written. */
    menu_order_hide_write(keys, 4, hidden, small, sizeof small);
    CHECK(strcmp(small, "bravo") == 0);
    menu_order_hide_parse(keys, 4, small, back);
    CHECK(!back[0] && back[1] && !back[2] && !back[3]);

    memset(buf, 'X', sizeof buf);
    menu_order_hide_write(keys, 4, hidden, buf, 6);
    CHECK(strcmp(buf, "bravo") == 0);
    CHECK(buf[6] == 'X' && buf[7] == 'X' && buf[8] == 'X' && buf[9] == 'X');
}

/* "settings hidden rows" over the real nine tree keys: a bit names a
 * default index, so it hides the same row wherever the saved order puts
 * it, and carries no Settings Mode input -- the flag hides in both modes
 * by construction (widgets/menu.c ANDs it with the mode filter). */
static void test_settings_hidden_rows(void)
{
    unsigned char hidden[9];
    unsigned char back[9];
    char buf[128];
    char copy[128];
    char value[] = "settingsmode, search";
    char again[] = "settingsmode, search";
    int i;

    menu_order_hide_parse(settings_keys, 9, value, hidden);
    CHECK(hidden[0] && hidden[7] && hidden_bits(hidden, 9) == 2);
    CHECK(menu_order_hide_is_changed(9, hidden));

    /* Written in key-table order, and reads back with the same bits. */
    menu_order_hide_write(settings_keys, 9, hidden, buf, sizeof buf);
    CHECK(strcmp(buf, "search, settingsmode") == 0);
    strcpy(copy, buf);
    menu_order_hide_parse(settings_keys, 9, copy, back);
    CHECK(memcmp(back, hidden, sizeof hidden) == 0);

    /* Reverse the display order: default index 7 (settingsmode) now sits
     * at position 1, and the bit followed the row, not the position. The
     * row at position 7 is default 1 (sound), which stays shown. */
    menu_order_set_default(&settings_desc);
    for (i = 0; i < 9; i++)
        settings_order[i] = (unsigned char)(8 - i);
    CHECK(menu_order_default_index(&settings_desc, 1) == 7);
    CHECK(hidden[menu_order_default_index(&settings_desc, 1)]);
    CHECK(!hidden[menu_order_default_index(&settings_desc, 7)]);

    /* Re-parsing the persisted value under the reversed order changes no
     * bit: hide state is independent of display order. */
    menu_order_hide_parse(settings_keys, 9, again, back);
    CHECK(memcmp(back, hidden, sizeof hidden) == 0);
    menu_order_set_default(&settings_desc);

    /* Load Default clears the flags. */
    menu_order_hide_clear(9, hidden);
    CHECK(!menu_order_hide_is_changed(9, hidden));
    menu_order_hide_write(settings_keys, 9, hidden, buf, sizeof buf);
    CHECK(buf[0] == '\0');
    printf("m8-p1: settings hidden rows round-trip by default index\n");
}

/* ---- m8: the label slugifier --------------------------------------------- */

static void check_slug(const char *label, const char *expected)
{
    char out[32];

    menu_order_key_from_label(label, out, sizeof out);
    CHECK(strcmp(out, expected) == 0);
}

static void test_key_from_label(void)
{
    char small[5];
    char one[1];

    check_slug("Sound Settings", "sound-settin");
    check_slug("ABC123", "abc123");
    check_slug("Now Playing!", "now-playing");
    check_slug("  --Playback--  ", "playback");
    check_slug("a  b___c!!d", "a-b-c-d");
    check_slug("Settings Mode", "settings-mod");
    check_slug("", "row");
    check_slug("-!--", "row");
    check_slug(NULL, "row");

    /* Truncated to 12 chars, with a trailing '-' at the cut dropped. */
    check_slug("abcdefghijklmnop", "abcdefghijkl");
    check_slug("abcdefghijk-lmnop", "abcdefghijk");
    check_slug("Background Colour Settings", "background-c");

    /* Two labels that differ only in case and punctuation slug alike --
     * the duplicate the Music menu's -2, -3 suffixes exist for -- and a
     * label already carrying a suffix keeps it. */
    check_slug("Music Menu", "music-menu");
    check_slug("Music  Menu!", "music-menu");
    check_slug("Row 2", "row-2");

    /* A shorter buffer caps the key at out_len-1, never past it. */
    menu_order_key_from_label("sound-settings", small, sizeof small);
    CHECK(strcmp(small, "soun") == 0);
    menu_order_key_from_label("sound-settings", one, sizeof one);
    CHECK(one[0] == '\0');
    printf("m8-p1: key_from_label cases pass\n");
}

/* ---- m8: the twelve new cfg names against the shipped set ---------------- */

/* The contract section 2 names, in order. */
static const char *const m8_new_names[] = {
    "settings hidden rows",
    "music menu order",
    "menu hidden context wps-playlist-menu",
    "menu hidden context queue-menu",
    "menu hidden context browser-playlist-menu",
    "menu hidden context cat-playlist-menu",
    "menu hidden context book-cat-menu",
    "menu hidden context set-as-dir-menu",
    "menu hidden context more-menu",
    "menu hidden context manage-menu",
    "menu hidden context wps-more-menu",
    "menu hidden context browser-context-menu",
};

/* Shipped names no table walks: the legacy order lines, the eight kind
 * hide lines and the Music menu's two shipped lines. */
static const char *const m8_shipped_extra[] = {
    "root menu order",
    "settings menu order",
    "wps context menu order",
    "context hidden now playing",
    "context hidden track",
    "context hidden album",
    "context hidden artist",
    "context hidden folder",
    "context hidden book",
    "context hidden podcast",
    "context hidden reading",
    "music menu hidden",
    "music menu signature",
};

/* The first 47 chars of 'name' (MENU_ORDER_NAME_MAX-1 usable) in out. */
static void truncated47(const char *name, char *out, size_t out_len)
{
    size_t len = strlen(name);

    if (len > MENU_ORDER_NAME_MAX - 1)
        len = MENU_ORDER_NAME_MAX - 1;
    if (len >= out_len)
        len = out_len - 1;
    memcpy(out, name, len);
    out[len] = '\0';
}

static bool name47_collides(const char *name)
{
    char mine[MENU_ORDER_NAME_MAX];
    char other[MENU_ORDER_NAME_MAX];
    unsigned i;

    truncated47(name, mine, sizeof mine);
    for (i = 0; i < menu_order_tables_settings_count; i++)
    {
        truncated47(menu_order_tables_settings[i]->name, other,
                    sizeof other);
        if (strcmp(mine, other) == 0)
            return true;
    }
    for (i = 0; i < menu_order_tables_context_count; i++)
    {
        truncated47(menu_order_tables_context[i]->name, other,
                    sizeof other);
        if (strcmp(mine, other) == 0)
            return true;
    }
    for (i = 0; i < sizeof(m8_shipped_extra)
                  / sizeof(m8_shipped_extra[0]); i++)
    {
        truncated47(m8_shipped_extra[i], other, sizeof other);
        if (strcmp(mine, other) == 0)
            return true;
    }
    return false;
}

static void test_m8_new_names(void)
{
    unsigned i, j;

    for (i = 0; i < sizeof(m8_new_names) / sizeof(m8_new_names[0]); i++)
    {
        CHECK(strlen(m8_new_names[i]) < MENU_ORDER_NAME_MAX);
        CHECK(!name47_collides(m8_new_names[i]));
        for (j = i + 1; j < sizeof(m8_new_names)
                          / sizeof(m8_new_names[0]); j++)
        {
            char a[MENU_ORDER_NAME_MAX], b[MENU_ORDER_NAME_MAX];

            truncated47(m8_new_names[i], a, sizeof a);
            truncated47(m8_new_names[j], b, sizeof b);
            CHECK(strcmp(a, b) != 0);
        }
    }

    /* The Settings hide line at its worst -- every row hidden -- fits the
     * line buffer beside its name. */
    CHECK(strlen("settings hidden rows") + 2
          + 9 * (MENU_ORDER_KEY_MAX - 1 + 2) <= MENU_ORDER_LINE_MAX);
    printf("m8-p1: 12 new names <=47 chars, unique after truncation\n");
}

/* ---- m9: the Edit Context Menus picker's own order line ------------------ */

/* m9-01: the picker is a table descriptor, so its name is already checked by
 * check_table() for exact uniqueness and for the <=47 cap; this asserts it is
 * registered, holds the 8 rows, and does not collide with any *other* shipped
 * name after the 47-char truncation (the m6-05 rule). It must skip itself:
 * name47_collides() walks the tables that now include this descriptor. */
static void test_m9_edit_context_menus_name(void)
{
    static const char name[] = "menu order settings edit-context-menus-menu";
    struct menu_order *found = NULL;
    char mine[MENU_ORDER_NAME_MAX], other[MENU_ORDER_NAME_MAX];
    unsigned i;

    CHECK(strlen(name) < MENU_ORDER_NAME_MAX);
    truncated47(name, mine, sizeof mine);

    for (i = 0; i < menu_order_tables_settings_count; i++)
    {
        const struct menu_order *desc = menu_order_tables_settings[i];

        if (strcmp(desc->name, name) == 0)
        {
            found = (struct menu_order *)desc;
            continue; /* never collide with itself */
        }
        truncated47(desc->name, other, sizeof other);
        CHECK(strcmp(mine, other) != 0);
    }
    for (i = 0; i < menu_order_tables_context_count; i++)
    {
        truncated47(menu_order_tables_context[i]->name, other, sizeof other);
        CHECK(strcmp(mine, other) != 0);
    }
    for (i = 0; i < sizeof(m8_shipped_extra)
                  / sizeof(m8_shipped_extra[0]); i++)
    {
        truncated47(m8_shipped_extra[i], other, sizeof other);
        CHECK(strcmp(mine, other) != 0);
    }
    for (i = 0; i < sizeof(m8_new_names) / sizeof(m8_new_names[0]); i++)
    {
        truncated47(m8_new_names[i], other, sizeof other);
        CHECK(strcmp(mine, other) != 0);
    }

    CHECK(found != NULL);
    CHECK(found->count == 8);
    CHECK(found->flags == MENU_ORDER_F_DEFAULT);
    printf("m9: %s is %u chars, 8 rows, unique after truncation\n",
           name, (unsigned)strlen(name));
}

/* ---- m10: read-back -- stored order is the editor display order -------- */

/* One stored value, built from an explicit permutation of default indices:
 * the case then asserts order[], the display mapping and the bound rows
 * against that same permutation, and that a write returns this string. */
static void m10_join_keys(const struct menu_order *desc,
                          const unsigned char *perm, unsigned count,
                          char *buf, size_t buf_len)
{
    size_t pos = 0;
    unsigned i;

    buf[0] = '\0';
    for (i = 0; i < count; i++)
    {
        int n = snprintf(buf + pos, buf_len - pos, "%s%s", i ? ", " : "",
                         desc->keys[perm[i]]);

        CHECK(n >= 0 && (size_t)n < buf_len - pos);
        if (n < 0 || (size_t)n >= buf_len - pos)
            break;
        pos += (size_t)n;
    }
}

/* order[] and the editor's display->default mapping both equal perm[]. */
static void m10_check_order(const struct menu_order *desc,
                            const unsigned char *perm, unsigned count)
{
    unsigned i;

    CHECK(desc->count == count);
    for (i = 0; i < count; i++)
    {
        CHECK(desc->order[i] == perm[i]);
        CHECK(menu_order_default_index(desc, i) == perm[i]);
    }
}

/* The default order, in order[] and through the display mapping. */
static void m10_check_default_order(const struct menu_order *desc,
                                    unsigned count)
{
    unsigned i;

    CHECK(desc->count == count);
    CHECK(!menu_order_is_changed(desc));
    for (i = 0; i < count; i++)
    {
        CHECK(desc->order[i] == (unsigned char)i);
        CHECK(menu_order_default_index(desc, i) == (unsigned char)i);
    }
}

/* rows[i] is default_rows[perm[i]], and the source copy never moved. */
static void m10_check_rows(const void *const *rows,
                           const void *const *dflt_rows,
                           const unsigned char *perm, unsigned count)
{
    unsigned i;

    for (i = 0; i < count; i++)
    {
        CHECK(rows[i] == dflt_rows[perm[i]]);
        CHECK(dflt_rows[i] == (const void *)(uintptr_t)(i + 1));
    }
}

/* Reset a real descriptor to its default order and prove its bound rows
 * and its order[] both read back as identity. Every real descriptor in
 * this section ends its case through here. */
static void m10_reset_bound(struct menu_order *desc,
                            const void *const *rows,
                            const void *const *dflt_rows, unsigned count)
{
    unsigned i;

    menu_order_cfg_set_default(desc);
    m10_check_default_order(desc, count);
    for (i = 0; i < count; i++)
        CHECK(rows[i] == dflt_rows[i]);
}

/* m10-picker: the real 8-entry Edit Context Menus descriptor. A permuted
 * stored string loads and applies over a synthetic 8-row pointer array
 * (the live submenus[] shape), the written string is that string, and
 * reset-to-default followed by loading the written string reproduces the
 * same permutation -- the reopen/restart read-back. */
static void test_m10_picker_readback(void)
{
    static const unsigned char perm[8] = {
        7, 0, 2, 1, 4, 3, 6, 5
    };
    static const void *rows[MENU_ORDER_ROWS_MAX];
    static const void *dflt_rows[MENU_ORDER_ROWS_MAX];
    struct menu_order *desc = &menu_order_settings_edit_context_menus_menu;
    char stored[MENU_ORDER_LINE_MAX];
    char copy[MENU_ORDER_LINE_MAX];
    char written[MENU_ORDER_LINE_MAX];
    unsigned i;

    CHECK(strcmp(desc->name,
                 "menu order settings edit-context-menus-menu") == 0);
    CHECK(key_count(desc) == 8);

    menu_order_cfg_set_default(desc); /* normalize on the previous binding */
    for (i = 0; i < 8; i++)
        rows[i] = dflt_rows[i] = (const void *)(uintptr_t)(i + 1);
    menu_order_bind(desc, rows, sizeof rows[0]);
    CHECK(desc->count == 8);
    CHECK(menu_order_of(rows) == desc);

    m10_join_keys(desc, perm, 8, stored, sizeof stored);
    strcpy(copy, stored);
    menu_order_cfg_load(desc, true, copy);
    m10_check_order(desc, perm, 8);
    m10_check_rows(rows, dflt_rows, perm, 8);

    menu_order_write(desc, written, sizeof written);
    CHECK(strcmp(written, stored) == 0);
    printf("m10-picker: edit-context-menus-menu stored order applies, "
           "write round-trips\n");

    m10_reset_bound(desc, rows, dflt_rows, 8);
    strcpy(copy, written);
    menu_order_cfg_load(desc, true, copy);
    m10_check_order(desc, perm, 8);
    m10_check_rows(rows, dflt_rows, perm, 8);
    printf("m10-picker: reset then load of the written string reads "
           "back the same permutation\n");

    m10_reset_bound(desc, rows, dflt_rows, 8);
}

/* m10-kind: the real Track kind descriptor. The editor mapping
 * (menu_order_default_index at each display position) equals the stored
 * order, and the hide bit keys by default index: hiding default row 1
 * hides the row the order moved to display position 2, before and after
 * a reset, while the row now at display position 1 stays shown. */
static void test_m10_kind_readback(void)
{
    static const unsigned char perm[19] = {
        18, 0, 1, 3, 2, 5, 4, 7, 6, 9, 8, 11, 10, 13, 12, 15, 14, 17, 16
    };
    static const void *rows[MENU_ORDER_ROWS_MAX];
    static const void *dflt_rows[MENU_ORDER_ROWS_MAX];
    struct menu_order *desc = &menu_order_context_track_rows;
    unsigned char hidden[MENU_ORDER_ROWS_MAX];
    char hide_value[] = "play-similar"; /* keys[1] of track_rows */
    char stored[MENU_ORDER_LINE_MAX];
    char copy[MENU_ORDER_LINE_MAX];
    char written[MENU_ORDER_LINE_MAX];
    unsigned hide_default = 1, hide_pos = 0, i;

    CHECK(strcmp(desc->name, "menu order context track-rows") == 0);
    CHECK(key_count(desc) == 19);
    CHECK(strcmp(desc->keys[hide_default], hide_value) == 0);

    menu_order_cfg_set_default(desc); /* normalize on the previous binding */
    for (i = 0; i < 19; i++)
        rows[i] = dflt_rows[i] = (const void *)(uintptr_t)(i + 1);
    menu_order_bind(desc, rows, sizeof rows[0]);
    CHECK(desc->count == 19);
    CHECK(menu_order_of(rows) == desc);

    menu_order_hide_parse(desc->keys, 19, hide_value, hidden);
    CHECK(hidden[hide_default]);
    CHECK(hidden_bits(hidden, 19) == 1);

    m10_join_keys(desc, perm, 19, stored, sizeof stored);
    strcpy(copy, stored);
    menu_order_cfg_load(desc, true, copy);
    m10_check_order(desc, perm, 19);
    m10_check_rows(rows, dflt_rows, perm, 19);

    for (i = 0; i < 19; i++)
        if (menu_order_default_index(desc, i) == hide_default)
            hide_pos = i;
    CHECK(hide_pos == 2 && hide_pos != hide_default);
    CHECK(hidden[menu_order_default_index(desc, hide_pos)]);
    CHECK(rows[hide_pos] == dflt_rows[hide_default]);
    CHECK(!hidden[menu_order_default_index(desc, hide_default)]);
    CHECK(rows[hide_default] != dflt_rows[hide_default]);
    printf("m10-kind: track-rows mapping == stored order, hide bit keys "
           "by default index\n");

    menu_order_write(desc, written, sizeof written);
    CHECK(strcmp(written, stored) == 0);

    m10_reset_bound(desc, rows, dflt_rows, 19);
    CHECK(hidden[menu_order_default_index(desc, hide_default)]);
    CHECK(rows[hide_default] == dflt_rows[hide_default]);

    strcpy(copy, written);
    menu_order_cfg_load(desc, true, copy);
    m10_check_order(desc, perm, 19);
    m10_check_rows(rows, dflt_rows, perm, 19);
    CHECK(hidden[menu_order_default_index(desc, hide_pos)]);
    printf("m10-kind: write -> reset -> load reads back the same "
           "permutation and hide row\n");

    m10_reset_bound(desc, rows, dflt_rows, 19);
}

/* m10-fixed: the real Queue fixed descriptor. Loading the stored string
 * permutes the bound rows so rows[i] is default[order[i]]. */
static void test_m11_fixed_inert(void)
{
    static const unsigned char perm[3] = {2, 0, 1};
    static const void *dflt_rows[MENU_ORDER_ROWS_MAX];
    struct menu_order *desc = &menu_order_context_queue_menu;
    char stored[] = "once-last, once-next, once-later";
    char copy[64];
    char written[MENU_ORDER_LINE_MAX];
    unsigned i;

    /* m11-p3 cut the fixed binds: the real queue descriptor stays
     * registered and parsed but unbound. Give it the key count its load
     * walks (the bind that used to set it is gone) and prove the unbound
     * state honestly: no synthetic bind, rows stays NULL throughout. */
    CHECK(strcmp(desc->name, "menu order context queue-menu") == 0);
    CHECK(key_count(desc) == 3);
    desc->rows = NULL;
    desc->count = (unsigned char)key_count(desc);
    CHECK(desc->rows == NULL);

    strcpy(copy, stored);
    menu_order_cfg_load(desc, true, copy);
    for (i = 0; i < 3; i++)
        CHECK(desc->order[i] == perm[i]);

    menu_order_write(desc, written, sizeof written);
    CHECK(strcmp(written, stored) == 0);
    printf("m11-fixed-inert: unbound queue descriptor load -> write "
           "round-trips\n");

    for (i = 0; i < 3; i++)
        dflt_rows[i] = (const void *)(uintptr_t)(i + 1);
    menu_order_apply(desc);
    menu_order_build_display(desc, dflt_rows);
    CHECK(desc->rows == NULL);
    for (i = 0; i < 3; i++)
    {
        CHECK(desc->order[i] == perm[i]);
        CHECK(dflt_rows[i] == (const void *)(uintptr_t)(i + 1));
    }
    printf("m11-fixed-inert: apply/build_display drive nothing while "
           "unbound\n");

    menu_order_cfg_set_default(desc);
    m10_check_default_order(desc, 3);
    CHECK(desc->rows == NULL);
    printf("m11-fixed-inert: descriptor left unbound at identity\n");
}

/* m10-settings-replica: a seam replica (contract D4). The real descriptor
 * and its nine keys live in screens/main_menu.c:241-244, which this harness
 * does not compile; the replica copies those keys and mirrors the entry
 * invariant of screens/main_menu_config.c:265-278 -- at display position
 * i the live array holds the row, and keys[order[i]] is its key, so name
 * (live array[i]) and key (keys[order[i]]) always name the same row. */
static const char *const m10_settings_keys[] = {
    "search", "sound", "playback", "library", "appearance",
    "power", "system", "settingsmode", "changed", NULL,
}; /* copy of apps-ipod/screens/main_menu.c:241-244 */
static const unsigned char m10_settings_dflt[] = {0, 1, 2, 3, 4, 5, 6, 7, 8};
static unsigned char m10_settings_order[9];
static unsigned char m10_settings_applied[9];
static struct menu_order m10_settings_desc = {
    m10_settings_keys, m10_settings_dflt, m10_settings_order, 9,
    NULL, 0, NULL, 0, m10_settings_applied, false
};

static void test_m10_settings_replica(void)
{
    static const unsigned char perm[9] = {8, 7, 6, 5, 4, 3, 2, 1, 0};
    static const void *live[9];      /* stand-ins for main_menu_.submenus */
    static const void *live_dflt[9];
    struct menu_order *desc = &m10_settings_desc;
    char stored[MENU_ORDER_LINE_MAX];
    char copy[MENU_ORDER_LINE_MAX];
    char written[MENU_ORDER_LINE_MAX];
    unsigned i;

    for (i = 0; i < 9; i++)
        live[i] = live_dflt[i] = (const void *)(uintptr_t)(i + 1);
    menu_order_bind(desc, live, sizeof live[0]);
    CHECK(desc->count == 9);

    m10_join_keys(desc, perm, 9, stored, sizeof stored);
    strcpy(copy, stored);
    menu_order_cfg_load(desc, true, copy);
    m10_check_order(desc, perm, 9);
    m10_check_rows(live, live_dflt, perm, 9);
    for (i = 0; i < 9; i++)
    {
        unsigned enc = (unsigned)(uintptr_t)live[i] - 1;

        CHECK(enc == perm[i]);
        CHECK(strcmp(desc->keys[desc->order[i]], desc->keys[enc]) == 0);
    }

    menu_order_write(desc, written, sizeof written);
    CHECK(strcmp(written, stored) == 0);
    printf("m10-settings-replica: live name and keys[order[i]] agree "
           "at every position\n");

    m10_reset_bound(desc, live, live_dflt, 9);
    strcpy(copy, written);
    menu_order_cfg_load(desc, true, copy);
    m10_check_order(desc, perm, 9);
    m10_check_rows(live, live_dflt, perm, 9);
    for (i = 0; i < 9; i++)
        CHECK(strcmp(desc->keys[desc->order[i]],
                     desc->keys[perm[i]]) == 0);
    printf("m10-settings-replica: write -> reset -> load keeps the "
           "keys[order[i]] sequence\n");

    m10_reset_bound(desc, live, live_dflt, 9);
}

/* m10-music-replica: a seam replica (contract D4). The real descriptor
 * lives in screens/browse/browser_db.c:4027-4030 over slug-derived keys
 * (root_row_derive_key, browser_db.c:4060-4069); its entry reads the parse
 * index at a display position from order[pos] (browser_db.c:4049-4058,
 * drawn at :4212-4216), and the hide mask keys by parse index, never by
 * display position (:4016-4019). The replica's keys stand in for those
 * slugs; the descriptor stays unbound, so order[] holds parse indices
 * beside the parsed rows and the parsed array itself never permutes. */
static const char *const m10_music_keys[] = {
    "artists", "albums", "tracks", "genres", "popular", "recent", NULL
};
static unsigned char m10_music_order[6];
static struct menu_order m10_music_desc = {
    m10_music_keys, NULL, m10_music_order, 6, NULL, 0, NULL, 0, NULL, false
};

static void test_m10_music_replica(void)
{
    static const unsigned char perm[6] = {5, 2, 0, 4, 1, 3};
    static const void *parsed[6]; /* the parse rows, enc(i) = i + 1 */
    struct menu_order *desc = &m10_music_desc;
    unsigned char hidden[6];
    char hide_value[] = "recent"; /* parse index 5 */
    char stored[MENU_ORDER_LINE_MAX];
    char copy[MENU_ORDER_LINE_MAX];
    char written[MENU_ORDER_LINE_MAX];
    unsigned hide_parse = 5, hide_pos = 0, i;

    for (i = 0; i < 6; i++)
        parsed[i] = (const void *)(uintptr_t)(i + 1);

    menu_order_hide_parse(desc->keys, 6, hide_value, hidden);
    CHECK(hidden[hide_parse]);
    CHECK(hidden_bits(hidden, 6) == 1);

    m10_join_keys(desc, perm, 6, stored, sizeof stored);
    strcpy(copy, stored);
    menu_order_load(desc, copy);
    m10_check_order(desc, perm, 6);
    for (i = 0; i < 6; i++)
        if (menu_order_default_index(desc, i) == hide_parse)
            hide_pos = i;
    CHECK(hide_pos == 0 && hide_pos != hide_parse);
    for (i = 0; i < 6; i++)
    {
        /* order[pos] holds parse indices; the parsed rows never move. */
        CHECK(desc->order[i] == perm[i]);
        CHECK(parsed[desc->order[i]]
              == (const void *)(uintptr_t)(perm[i] + 1));
        CHECK(parsed[i] == (const void *)(uintptr_t)(i + 1));
        CHECK(hidden[desc->order[i]] == (perm[i] == hide_parse));
    }
    CHECK(hidden[menu_order_default_index(desc, hide_pos)]);
    printf("m10-music-replica: order[pos] holds parse indices, hide "
           "bit keys by parse index\n");

    menu_order_write(desc, written, sizeof written);
    CHECK(strcmp(written, stored) == 0);

    menu_order_set_default(desc);
    m10_check_default_order(desc, 6);
    CHECK(hidden[menu_order_default_index(desc, hide_parse)]);
    for (i = 0; i < 6; i++)
        CHECK(parsed[i] == (const void *)(uintptr_t)(i + 1));

    strcpy(copy, written);
    menu_order_load(desc, copy);
    m10_check_order(desc, perm, 6);
    CHECK(hidden[menu_order_default_index(desc, hide_pos)]);
    printf("m10-music-replica: write -> reset -> load reads back the "
           "same parse-index order\n");

    menu_order_set_default(desc);
    CHECK(!menu_order_is_changed(desc));
}

/* ---- m11: picker shipped order + seam gesture parity -------------------- */

/* m11-picker-shipped: the real picker descriptor
 * (menu_order_settings_edit_context_menus_menu) over a synthetic 8-row
 * pointer array. Its default order is the identity (dflt is NULL), and that
 * identity must be the 8 shipped keys in picker order, so a reset
 * descriptor reproduces the shipped list exactly (contract section 4). */
static void test_m11_picker_shipped(void)
{
    /* menu_order_tables_settings.c (key order), the order of the rows in
     * theme_settings.c: the eight kinds in shipped order. */
    static const char *const shipped[8] = {
        "now-playing", "track", "album", "artist", "folder", "audiobook",
        "podcast", "book",
    };
    static const unsigned char perm[8] = {
        7, 0, 2, 1, 4, 3, 6, 5
    };
    static const void *rows[MENU_ORDER_ROWS_MAX];
    static const void *dflt_rows[MENU_ORDER_ROWS_MAX];
    struct menu_order *desc = &menu_order_settings_edit_context_menus_menu;
    char stored[MENU_ORDER_LINE_MAX];
    char copy[MENU_ORDER_LINE_MAX];
    char written[MENU_ORDER_LINE_MAX];
    unsigned i;

    CHECK(strcmp(desc->name,
                 "menu order settings edit-context-menus-menu") == 0);
    CHECK(strlen(desc->name) == 43);
    CHECK(key_count(desc) == 8);
    CHECK(desc->dflt == NULL); /* NULL default order is the identity */
    for (i = 0; i < 8; i++)
        CHECK(strcmp(desc->keys[i], shipped[i]) == 0);

    menu_order_cfg_set_default(desc); /* normalize on the previous binding */
    for (i = 0; i < 8; i++)
        rows[i] = dflt_rows[i] = (const void *)(uintptr_t)(i + 1);
    menu_order_bind(desc, rows, sizeof rows[0]);
    CHECK(desc->count == 8);
    CHECK(menu_order_of(rows) == desc);
    m10_check_default_order(desc, 8);
    for (i = 0; i < 8; i++)
        CHECK(strcmp(desc->keys[desc->order[i]], shipped[i]) == 0);
    printf("m11-picker-shipped: 8 keys in shipped order, default is "
           "that identity\n");

    m10_join_keys(desc, perm, 8, stored, sizeof stored);
    strcpy(copy, stored);
    menu_order_cfg_load(desc, true, copy);
    m10_check_order(desc, perm, 8);
    m10_check_rows(rows, dflt_rows, perm, 8);

    menu_order_write(desc, written, sizeof written);
    CHECK(strcmp(written, stored) == 0);
    printf("m11-picker-shipped: permuted load -> write round-trips\n");

    /* Reset to default and apply: exactly the shipped identity again. The
     * descriptor stays reset to identity when this case ends. */
    menu_order_cfg_set_default(desc);
    menu_order_apply(desc);
    m10_check_default_order(desc, 8);
    for (i = 0; i < 8; i++)
    {
        CHECK(rows[i] == dflt_rows[i]);
        CHECK(strcmp(desc->keys[desc->order[i]], shipped[i]) == 0);
    }
    printf("m11-picker-shipped: reset restores the shipped identity "
           "order\n");
}

/* m11-saved18-degrades: a stored 18-slug picker line (the 10 dead fixed
 * slugs interleaved among the 8 kind slugs) loads against the real 8-key
 * picker descriptor: unknown slugs are skipped, order[] holds exactly the
 * 8 kind slugs in their relative stored order, and the write emits only
 * kind slugs (contract section 9, the m2 degradation rule). */
static void test_m11_saved18_degrades(void)
{
    static const char *const kinds_in_stored_order[8] = {
        "book", "now-playing", "album", "artist",
        "folder", "audiobook", "podcast", "track",
    };
    struct menu_order *desc = &menu_order_settings_edit_context_menus_menu;
    char stored[] =
        "queue, book, wps-playlist, now-playing, more, album, onplay, "
        "artist, set-as, folder, manage, audiobook, wps-more, podcast, "
        "cat-playlist, track, playing-next, book-cat";
    char copy[256];
    char written[MENU_ORDER_LINE_MAX];
    unsigned i;

    CHECK(strcmp(desc->name,
                 "menu order settings edit-context-menus-menu") == 0);
    CHECK(key_count(desc) == 8);
    desc->rows = NULL;
    desc->count = (unsigned char)key_count(desc);
    menu_order_cfg_set_default(desc);
    m10_check_default_order(desc, 8);

    strcpy(copy, stored);
    menu_order_cfg_load(desc, true, copy);

    CHECK(desc->count == 8);
    for (i = 0; i < 8; i++)
    {
        CHECK(strcmp(desc->keys[desc->order[i]],
                     kinds_in_stored_order[i]) == 0);
        CHECK(key_index_of(desc, kinds_in_stored_order[i]) >= 0);
    }
    printf("m11-saved18-degrades: 18-slug line loads, order[] is the "
           "8 kind slugs in stored relative order\n");

    menu_order_write(desc, written, sizeof written);
    CHECK(strcmp(written,
                 "book, now-playing, album, artist, folder, audiobook, "
                 "podcast, track") == 0);
    printf("m11-saved18-degrades: write emits only kind slugs\n");

    menu_order_cfg_set_default(desc);
    m10_check_default_order(desc, 8);
}

/* m11-gesture-parity: seam replicas (contract section 4). The on-screen
 * gesture bodies are not compiled here -- what the harness pins is the
 * action sequence both editors share at the seam, and the gesture itself
 * is pinned by m11-p2's source assertions and the owner's device check
 * (contract section 4; decision D4). The real descriptors have different
 * key tables (Settings: screens/main_menu.c:241-244, copied in the
 * m10-settings replica; Music: slug-derived keys from
 * screens/browse/browser_db.c:4027-4030, stood in for by the m10-music
 * replica), so the two replicas below share the m10-music stand-in table:
 * a shared table is what makes "the same stored string" well-defined.
 * What differs is the binding and the persistence path, as in the m10
 * replicas: the Settings replica is bound and persists by feeding the
 * editor's display string back through the load (save_settings_to_cfg,
 * screens/main_menu_config.c:302-318); the Music replica is unbound,
 * order[] holds default indices beside parsed rows that never move, and
 * it persists by mapping the editor rows back into order[]
 * (apply_editor_order, screens/music_menu_config.c:144-166, via
 * save_rows :168-185). The grab/swap/drop step itself mirrors one step
 * of move_item (main_menu_config.c:367-379) and order_carry
 * (music_menu_config.c:251-269): swap the grabbed display row with its
 * neighbour in the editor's display list.
 *
 * m11-kind-parity adds the kind editor as a third replica, named as a
 * replica: a stand-in descriptor sharing the same table, bound like a
 * kind descriptor (menu_order_cfg_load applies it to its rows) and
 * persisted the way the kind editor's commit path persists -- the
 * drop is one relocation in descriptor order (the order_move shape
 * behind context_menu_kind_order_move), the bound rows rebuilt from
 * order[] at the next show, and the write is the descriptor's own.
 * It runs the same action
 * sequence as the Settings (Main) replica. "No separate screen
 * entered" is NOT asserted here: this harness compiles no screen
 * code, so that half is pinned by m11-p4's source-grep acceptance
 * and the owner's device check, not by this test. */
static unsigned char m11_parity_settings_order[6];
static unsigned char m11_parity_settings_applied[6];
static struct menu_order m11_parity_settings_desc = {
    m10_music_keys, NULL, m11_parity_settings_order, 6, NULL, 0, NULL, 0,
    m11_parity_settings_applied, false
};
static unsigned char m11_parity_music_order[6];
static struct menu_order m11_parity_music_desc = {
    m10_music_keys, NULL, m11_parity_music_order, 6, NULL, 0, NULL, 0,
    NULL, false
};
static unsigned char m11_parity_kind_order[6];
static unsigned char m11_parity_kind_applied[6];
static struct menu_order m11_parity_kind_desc = {
    m10_music_keys, NULL, m11_parity_kind_order, 6, NULL, 0, NULL, 0,
    m11_parity_kind_applied, false
};

/* One move_item / order_carry step: the rows at two display positions
 * trade places in the editor's display list. */
static void m11_swap_display(unsigned char *editor, unsigned a, unsigned b)
{
    unsigned char tmp = editor[a];

    editor[a] = editor[b];
    editor[b] = tmp;
}

static void test_m11_gesture_parity(void)
{
    static const unsigned char stored_perm[6] = {5, 2, 0, 4, 1, 3};
    static const unsigned char swapped_perm[6] = {2, 5, 0, 4, 1, 3};
    static const char swapped_string[] =
        "tracks, recent, artists, popular, albums, genres";
    static const void *live[6];      /* stand-ins for main_menu_.submenus */
    static const void *live_dflt[6];
    static const void *kind_live[6]; /* stand-ins for a kind's menu rows */
    static const void *kind_live_dflt[6];
    static const void *parsed[6];    /* the parse rows, enc(i) = i + 1 */
    struct menu_order *settings = &m11_parity_settings_desc;
    struct menu_order *music = &m11_parity_music_desc;
    struct menu_order *kind = &m11_parity_kind_desc;
    unsigned char settings_editor[6], music_editor[6], kind_editor[6];
    unsigned char settings_hidden[6], music_hidden[6], kind_hidden[6];
    unsigned char hidden_before[6];
    char hide_settings[] = "recent"; /* the grabbed row, default index 5 */
    char hide_music[] = "recent";
    char hide_kind[] = "recent";
    char stored[MENU_ORDER_LINE_MAX], copy[MENU_ORDER_LINE_MAX];
    char swapped_buf[MENU_ORDER_LINE_MAX];
    char settings_written[MENU_ORDER_LINE_MAX];
    char music_written[MENU_ORDER_LINE_MAX];
    char kind_written[MENU_ORDER_LINE_MAX];
    char hide_out[MENU_ORDER_LINE_MAX];
    unsigned i;
    const unsigned grab = 0; /* display position of the grabbed row */
    const unsigned grabbed_default = 5;

    /* The same stored string feeds both replicas. */
    m10_join_keys(settings, stored_perm, 6, stored, sizeof stored);
    CHECK(strcmp(stored,
                 "recent, tracks, artists, popular, albums, genres") == 0);

    for (i = 0; i < 6; i++)
    {
        live[i] = live_dflt[i] = (const void *)(uintptr_t)(i + 1);
        kind_live[i] = kind_live_dflt[i] = (const void *)(uintptr_t)(i + 1);
        parsed[i] = (const void *)(uintptr_t)(i + 1);
    }
    menu_order_bind(settings, live, sizeof live[0]);
    CHECK(settings->count == 6);
    menu_order_bind(kind, kind_live, sizeof kind_live[0]);
    CHECK(kind->count == 6);

    /* Load + apply on both replicas, in each replica's own mode. */
    strcpy(copy, stored);
    menu_order_cfg_load(settings, true, copy);
    m10_check_order(settings, stored_perm, 6);
    m10_check_rows(live, live_dflt, stored_perm, 6);
    for (i = 0; i < 6; i++)
        settings_editor[i] = settings->order[i];

    strcpy(copy, stored);
    menu_order_load(music, copy);
    m10_check_order(music, stored_perm, 6);
    for (i = 0; i < 6; i++)
        music_editor[i] = music->order[i];

    /* The kind replica binds and loads like the Settings replica: the
     * cfg load applies the stored order to its bound rows, and its
     * editor list is the descriptor order (display position ->
     * default index), as the kind editor's edit_mapping is. */
    strcpy(copy, stored);
    menu_order_cfg_load(kind, true, copy);
    m10_check_order(kind, stored_perm, 6);
    m10_check_rows(kind_live, kind_live_dflt, stored_perm, 6);
    for (i = 0; i < 6; i++)
        kind_editor[i] = kind->order[i];

    /* The grabbed row's hide bit, keyed by its default index. */
    menu_order_hide_parse(settings->keys, 6, hide_settings,
                          settings_hidden);
    menu_order_hide_parse(music->keys, 6, hide_music, music_hidden);
    menu_order_hide_parse(kind->keys, 6, hide_kind, kind_hidden);
    memcpy(hidden_before, settings_hidden, sizeof hidden_before);
    CHECK(settings_hidden[grabbed_default]);
    CHECK(music_hidden[grabbed_default]);
    CHECK(kind_hidden[grabbed_default]);
    CHECK(hidden_bits(settings_hidden, 6) == 1);
    CHECK(memcmp(settings_hidden, music_hidden, sizeof settings_hidden) == 0);
    CHECK(memcmp(settings_hidden, kind_hidden, sizeof settings_hidden) == 0);
    CHECK(menu_order_default_index(settings, grab) == grabbed_default);
    CHECK(menu_order_default_index(music, grab) == grabbed_default);
    CHECK(menu_order_default_index(kind, grab) == grabbed_default);
    CHECK(!settings_hidden[grab]);

    /* Grab the row at display position 0 and swap it one step down --
     * the move_item / order_carry step both editors perform -- then
     * drop it (Select). The drop itself changes nothing at the seam:
     * the editor display list already holds the result. */
    m11_swap_display(settings_editor, grab, grab + 1);
    m11_swap_display(music_editor, grab, grab + 1);
    m11_swap_display(kind_editor, grab, grab + 1);
    for (i = 0; i < 6; i++)
    {
        CHECK(settings_editor[i] == swapped_perm[i]);
        CHECK(music_editor[i] == swapped_perm[i]);
        CHECK(kind_editor[i] == swapped_perm[i]);
    }

    /* Persist + write, each replica by its own path. */
    m10_join_keys(settings, settings_editor, 6, swapped_buf,
                  sizeof swapped_buf);
    CHECK(strcmp(swapped_buf, swapped_string) == 0);
    strcpy(copy, swapped_buf);
    menu_order_cfg_load(settings, true, copy);
    m10_check_order(settings, swapped_perm, 6);
    m10_check_rows(live, live_dflt, swapped_perm, 6);
    menu_order_write(settings, settings_written, sizeof settings_written);
    CHECK(strcmp(settings_written, swapped_string) == 0);

    for (i = 0; i < 6; i++)
        music->order[i] = music_editor[i];
    m10_check_order(music, swapped_perm, 6);
    for (i = 0; i < 6; i++)
        CHECK(parsed[i] == (const void *)(uintptr_t)(i + 1));
    menu_order_write(music, music_written, sizeof music_written);
    CHECK(strcmp(music_written, swapped_string) == 0);

    /* The kind replica's drop: one relocation in descriptor order --
     * the order_move shape behind context_menu_kind_order_move --
     * from the grab position to the drop position. The descriptor's
     * apply is pending-gated and a bare relocation does not pend it;
     * the bound rows are rebuilt from order[] at the next show, by
     * menu_order_build_display over the default rows, as the kind
     * menu's show does. Its write is the descriptor's own. */
    {
        unsigned char moved = kind->order[grab];
        unsigned from = grab, to = grab + 1;

        while (from < to)
        {
            kind->order[from] = kind->order[from + 1];
            from++;
        }
        kind->order[to] = moved;
    }
    menu_order_build_display(kind, kind_live_dflt);
    m10_check_order(kind, swapped_perm, 6);
    m10_check_rows(kind_live, kind_live_dflt, swapped_perm, 6);
    for (i = 0; i < 6; i++)
        CHECK(kind->order[i] == kind_editor[i]);
    menu_order_cfg_write(kind, kind_written, sizeof kind_written);
    CHECK(strcmp(kind_written, swapped_string) == 0);

    /* Identical written string, identical permutation, on both. */
    CHECK(strcmp(settings_written, music_written) == 0);
    for (i = 0; i < 6; i++)
    {
        CHECK(settings->order[i] == music->order[i]);
        CHECK(settings->order[i] == swapped_perm[i]);
    }
    printf("m11-gesture-parity: same stored string, grab, one-step swap, "
           "drop and write give the identical string and permutation "
           "on both replicas\n");

    /* The kind replica ran the same sequence as Main's and wrote the
     * same string from the same permutation. */
    CHECK(strcmp(kind_written, settings_written) == 0);
    for (i = 0; i < 6; i++)
        CHECK(kind->order[i] == settings->order[i]);
    printf("m11-kind-parity: kind replica, same stored string, grab, "
           "one-step swap, drop and write give the identical string "
           "and permutation as Main\n");

    /* The hide bit never moved: it still keys by default index 5, not
     * by the display positions (0, then 1) the grabbed row occupied. */
    CHECK(memcmp(settings_hidden, hidden_before, sizeof hidden_before) == 0);
    CHECK(memcmp(music_hidden, hidden_before, sizeof hidden_before) == 0);
    CHECK(memcmp(kind_hidden, hidden_before, sizeof hidden_before) == 0);
    CHECK(menu_order_default_index(settings, grab + 1) == grabbed_default);
    CHECK(menu_order_default_index(music, grab + 1) == grabbed_default);
    CHECK(menu_order_default_index(kind, grab + 1) == grabbed_default);
    CHECK(settings_hidden[menu_order_default_index(settings, grab + 1)]);
    CHECK(music_hidden[menu_order_default_index(music, grab + 1)]);
    CHECK(kind_hidden[menu_order_default_index(kind, grab + 1)]);
    CHECK(!settings_hidden[grab] && !settings_hidden[grab + 1]);
    CHECK(!music_hidden[grab] && !music_hidden[grab + 1]);
    CHECK(!kind_hidden[grab] && !kind_hidden[grab + 1]);
    menu_order_hide_write(settings->keys, 6, settings_hidden, hide_out,
                          sizeof hide_out);
    CHECK(strcmp(hide_out, "recent") == 0);
    printf("m11-gesture-parity: hide bit still keys by default index "
           "after the swap\n");
    printf("m11-kind-parity: hide bit still keys by default index "
           "after the swap\n");

    /* Leave both replicas reset to the default order. */
    menu_order_cfg_set_default(settings);
    m10_check_default_order(settings, 6);
    for (i = 0; i < 6; i++)
        CHECK(live[i] == live_dflt[i]);
    menu_order_set_default(music);
    m10_check_default_order(music, 6);
    menu_order_cfg_set_default(kind);
    m10_check_default_order(kind, 6);
    for (i = 0; i < 6; i++)
        CHECK(kind_live[i] == kind_live_dflt[i]);
}

int main(void)
{
    test_set_default();
    test_round_trip();
    test_dash_and_empty_restore_default();
    test_unknown_and_duplicate_keys();
    test_absent_rows_follow_in_default_order();
    test_write_truncation_degrades();
    test_write_stays_inside_buf_len();
    test_long_garbage_never_passes_order();
    test_two_order_lines_round_trip_independently();
    test_truncated_settings_line_degrades();
    test_settings_reorder_round_trip();
    test_real_tables();
    test_kind_tables();
    test_hide_round_trip();
    test_hide_dash_empty_unknown_duplicate();
    test_hide_write_truncation_degrades();
    test_settings_hidden_rows();
    test_key_from_label();
    test_m8_new_names();
    test_m9_edit_context_menus_name();
    test_m10_picker_readback();
    test_m10_kind_readback();
    test_m11_fixed_inert();
    test_m10_settings_replica();
    test_m10_music_replica();
    test_m11_picker_shipped();
    test_m11_saved18_degrades();
    test_m11_gesture_parity();

    if (failures)
    {
        fprintf(stderr, "menu_order_test: %d failure(s)\n", failures);
        return 1;
    }
    printf("menu_order_test: all checks passed\n");
    return 0;
}

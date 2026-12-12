/***************************************************************************
 * One menu's reorderable rows and the order they are shown in.
 *
 * Pure: it uses no firmware header beyond the C library, so the same file
 * builds in the firmware and in the host test (tools/menu-order-test).
 ****************************************************************************/

#ifndef MENU_ORDER_H
#define MENU_ORDER_H

#include <stdbool.h>
#include <stddef.h>

/* One menu's reorderable rows and their live display order. */
struct menu_order {
    const char *const *keys;   /* one stable key per row, NULL-terminated */
    const unsigned char *dflt; /* default display order: row indices */
    unsigned char *order;      /* live display order: row indices */
    unsigned char count;       /* rows; dflt[] and order[] hold count entries */
    /* m6 appends. A descriptor bound to nothing is inert: it still parses,
     * writes and compares its order, but no menu shows it. */
    const char *name;          /* cfg line name, MENU_ORDER_NAME_MAX with NUL */
    unsigned char flags;       /* MENU_ORDER_F_* */
    const void *rows;          /* the menu's live row array, or NULL */
    unsigned char elem_size;   /* one row element's size in bytes */
    unsigned char *applied;    /* the order rows[] currently shows */
    bool pending;             /* order[] was parsed and not applied yet */
};

/* Parse the cfg value into desc->order: "key, key, ..." with optional
 * spaces; "-" restores the default order; unknown and duplicate keys are
 * ignored (first occurrence wins); rows absent from the string follow, in
 * default order. Never writes past desc->order[count]. */
void menu_order_load(struct menu_order *desc, char *value);

/* Write the live order as "key, key, ..." into buf (NUL-terminated),
 * cutting at buf_len; returns the end of the written text, the convention
 * of root_menu_write_to_cfg. Rows past the cut read back at their default
 * placement (the degradation documented at main_menu_config.c:41-46). */
char *menu_order_write(const struct menu_order *desc, char *buf, int buf_len);

/* True when the live order differs from the default order. */
bool menu_order_is_changed(const struct menu_order *desc);

/* Restore the default order. */
void menu_order_set_default(struct menu_order *desc);

/* The Settings tree's four custom-setting callbacks (main_menu.c); their
 * parameter lists are the root menu's four (root_menu.c:1618, 1754, 1878,
 * 1816). */
void settings_menu_order_load_from_cfg(void *setting, char *value);
char *settings_menu_order_write_to_cfg(void *setting, char *buf, int buf_len);
bool settings_menu_order_is_changed(void *setting, void *defaultval);
void settings_menu_order_set_default(void *setting, void *defaultval);

/* The Settings tree's hide flag ("settings hidden rows", main_menu.c): the
 * nine tree keys switched off, beside the order above. Its parameter lists
 * are the root menu's four, as there. */
void settings_hidden_rows_load_from_cfg(void *setting, char *value);
char *settings_hidden_rows_write_to_cfg(void *setting, char *buf, int buf_len);
bool settings_hidden_rows_is_changed(void *setting, void *defaultval);
void settings_hidden_rows_set_default(void *setting, void *defaultval);

/* m6: one descriptor per menu, held by the tables in
 * menu_order_tables.{h,c}. */

#define MENU_ORDER_MAX_DESCRIPTORS 128  /* registry capacity */
#define MENU_ORDER_KEY_MAX        13    /* longest key + NUL (cap 12) */
#define MENU_ORDER_NAME_MAX       48    /* longest cfg name + NUL */
#define MENU_ORDER_LINE_MAX       640   /* mirrors SETTINGS_MAX_LINE */
#define MENU_ORDER_ROWS_MAX       64    /* one menu's rows, order[] entries */

/* flags */
#define MENU_ORDER_F_DEFAULT 0x1 /* select-hold offers Load Default */

/* Bind a descriptor to the menu's live row array (pointer array or 16-bit
 * label array), idempotent, last bind wins. elem_size is sizeof one element.
 * The row count is read from desc->keys, and the first bind puts order[] and
 * applied[] in identity order, so it must come before a load. */
void menu_order_bind(struct menu_order *desc, const void *rows,
                     unsigned elem_size);

/* The descriptor bound to a live row array, or NULL. */
struct menu_order *menu_order_of(const void *rows);

/* Permute the bound rows so that rows[i] is default[order[i]]; idempotent.
 * Acts only on an order parsed since the last apply, so a carry that keeps
 * rows[] and order[] in step (p2) is left alone. */
void menu_order_apply(struct menu_order *desc);

/* The default row index shown at display position 'pos': order[pos]. A
 * position past the count reads as itself. */
unsigned char menu_order_default_index(const struct menu_order *desc,
                                       unsigned pos);

/* Fill the bound rows from 'dflt_rows' through order[]: the row at display
 * position pos is dflt_rows[order[pos]], applied[] follows, and no order
 * stays pending. The source rows are never written. */
void menu_order_build_display(struct menu_order *desc,
                              const void *dflt_rows);

/* The four cfg callbacks, one implementation for every descriptor.
 * 'value' is the stored setting flag; the caller keeps it, not this code. */
void menu_order_cfg_load(struct menu_order *desc, bool value, char *string);
char *menu_order_cfg_write(struct menu_order *desc, char *buf, int buf_len);
bool menu_order_cfg_is_changed(struct menu_order *desc);
void menu_order_cfg_set_default(struct menu_order *desc);

/* Hide-list codec over a menu's key table. hidden[] is one byte per key,
 * keyed by the key's index in the table (its default index, never a display
 * position), so reordering never moves a hide bit. */
void menu_order_hide_parse(const char *const *keys, unsigned count,
                           char *value, unsigned char *hidden);
char *menu_order_hide_write(const char *const *keys, unsigned count,
                            const unsigned char *hidden, char *buf,
                            int buf_len);
bool menu_order_hide_is_changed(unsigned count,
                                const unsigned char *hidden);
void menu_order_hide_clear(unsigned count, unsigned char *hidden);

/* Lowercase slug of a label: a-z 0-9 kept, everything else '-', runs
 * collapsed, trimmed, truncated to 12 chars with any trailing '-' dropped;
 * "row" if empty. At most out_len-1 chars are written. */
void menu_order_key_from_label(const char *label, char *out,
                               unsigned out_len);

/* Settings-tree hide state, maintained by the "settings hidden rows"
 * callbacks in main_menu.c. True when the tree row at default index 'idx'
 * is switched off. */
bool settings_tree_row_hidden(unsigned idx);

#endif

/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Menu layouts: which of a menu's fixed rows are shown, and in what order.
 * See menu_layout.c.
 ****************************************************************************/
#ifndef MENU_LAYOUT_H
#define MENU_LAYOUT_H

#include <stdbool.h>
#include <stdint.h>

/* Rows a layout can hold. A row's hidden bit is its index in a uint64_t. */
#define LAYOUT_MAX_ROWS 48

/* Longest key: config.cfg names a row by it, forever */
#define LAYOUT_KEY_MAX 12
/* A key literal, refused at compile time if longer than LAYOUT_KEY_MAX */
#define LAYOUT_KEY(k) \
    ((k) + 0 * sizeof(char[sizeof(k) <= LAYOUT_KEY_MAX + 1 ? 1 : -1]))

/* A row starts hidden */
#define LAYOUT_OFF  0x01
/* A row that cannot be hidden: the menu's only way to something */
#define LAYOUT_KEEP 0x02

struct layout_row {
    const char *key;
    short lang_id;          /* its label, or -1 when the menu names it */
    unsigned char flags;    /* LAYOUT_* */
};

/* What config.cfg holds for one menu. Lives in global_settings. */
struct layout_state {
    uint64_t hidden;
    unsigned char order[LAYOUT_MAX_ROWS];  /* row indices, first to last */
};

struct menu_layout {
    const struct layout_row *rows;
    int count;
    bool may_move;
    struct layout_state *state;
};

void layout_reset(const struct menu_layout *l);
bool layout_is_default(const struct menu_layout *l);

bool layout_hidden(const struct menu_layout *l, int row);
void layout_set_hidden(const struct menu_layout *l, int row, bool hidden);
/* The row at a position, counting hidden rows */
int layout_row_at(const struct menu_layout *l, int position);
/* Moves the row at 'from' to 'to', positions counting hidden rows */
void layout_move(const struct menu_layout *l, int from, int to);

/* config.cfg: an ordered list, "key, !key, ...". Unknown keys are ignored;
 * a row the line leaves out keeps its default visibility and goes after the
 * row it follows by default. */
void layout_parse(const struct menu_layout *l, char *value);
char *layout_format(const struct menu_layout *l, char *buf, int buf_len);

/* Appearance > Menus > Edit Menus: every row, hidden ones too, OK turning
 * one on or off. 'row_name' names a row whose lang_id is -1. Returns
 * MENU_ATTACHED_USB if USB was plugged in, else 0. */
int layout_editor(const struct menu_layout *l, const char *title,
                  const char *(*row_name)(int row));

#endif /* MENU_LAYOUT_H */

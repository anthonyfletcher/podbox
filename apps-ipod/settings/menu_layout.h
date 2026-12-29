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

/* Rows a layout can hold: a tagnavi menu's most (TAGMENU_MAX_ITEMS). A row's
 * hidden bit is its index in a uint64_t. */
#define LAYOUT_MAX_ROWS 64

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
    /* A menu whose rows come from a file, known only once it is parsed:
     * config.cfg's text is kept here until layout_bind() */
    char *pending;
    int pending_size;
};

void layout_reset(const struct menu_layout *l);

/* A file-built menu's rows, once parsed: the kept text is read against them.
 * Unbound first, before the file is parsed again, so the choices are kept as
 * text over the parse. */
void layout_bind(struct menu_layout *l, const struct layout_row *rows,
                 int count);
void layout_unbind(struct menu_layout *l);
bool layout_is_default(const struct menu_layout *l);

bool layout_hidden(const struct menu_layout *l, int row);
/* Refuses to hide a LAYOUT_KEEP row, or the last row shown */
void layout_set_hidden(const struct menu_layout *l, int row, bool hidden);
/* The row at a position, counting hidden rows */
int layout_row_at(const struct menu_layout *l, int position);

/* config.cfg: an ordered list, "key, !key, ...". Unknown keys are ignored;
 * a row the line leaves out keeps its default visibility and goes after the
 * row it follows by default. */
void layout_parse(const struct menu_layout *l, char *value);
char *layout_format(const struct menu_layout *l, char *buf, int buf_len);

/* Appearance > Menus > Edit Menus: every row, hidden ones too, OK turning
 * one on or off, hold Select to move one or reset the menu. 'row_name'
 * names a row whose lang_id is -1; 'row_offered', if given, leaves out the
 * rows it refuses (one the menu never draws). Returns MENU_ATTACHED_USB if
 * USB was plugged in, else 0. */
int layout_editor(const struct menu_layout *l, const char *title,
                  const char *(*row_name)(int row),
                  bool (*row_offered)(int row));

/* Hold Select on a layout's row where the menu is shown: Move (if the menu
 * moves) and Hide (unless the row must stay or is the last shown), then
 * 'more_lang' if it is not -1 -- the row's own choice, such as Explain. Hide
 * is saved at once; Move starts a carry from list position 'pos'.
 * LAYOUT_HOLD_ROOT is Menu pressed in it: out to the main menu, as Menu goes
 * from any list. With Menu set to go back it arrives as Back instead, and
 * the result is LAYOUT_HOLD_NONE. */
enum { LAYOUT_HOLD_NONE, LAYOUT_HOLD_HIDDEN, LAYOUT_HOLD_MOVE,
       LAYOUT_HOLD_MORE, LAYOUT_HOLD_USB, LAYOUT_HOLD_ROOT };
struct gui_synclist;
/* "Moved" or "Cancelled" over 'lists', drawn first: every move ends so */
void layout_carry_said(struct gui_synclist *lists, bool kept);
int layout_hold(const struct menu_layout *l, int row, int pos,
                struct gui_synclist *lists, int more_lang);
/* A carry of row 'row', at list position 'pos', started from a hold menu of
 * the list's own */
void layout_carry_begin(const struct menu_layout *l, int row, int pos);

/* The layout of a static menu (MAKE_MENU) whose rows are laid out by one --
 * row i being its submenus[i] -- or NULL */
struct menu_item_ex;
const struct menu_layout *menu_layout_of(const struct menu_item_ex *menu);

/* The layout whose row is being carried, or NULL; and the row carried last,
 * which a list keeps its cursor on */
const struct menu_layout *layout_carried(void);
int layout_carry_row(void);
/* For a simplelist's action callback while a row of it is carried: wheel
 * steps move the row past its neighbour, OK keeps the order (and saves it),
 * anything else puts it back. 'row_at' gives the layout row at a list
 * position, or -1 for a row that is not one; 'rebuild' redoes the list's
 * rows from the layout. Returns the action left for the list. */
int layout_carry_action(int action, struct gui_synclist *lists,
                        int (*row_at)(int pos), void (*rebuild)(void));

/* config.cfg handlers for one layout, named prefix_load_from_cfg and so on,
 * for its CUSTOM_SETTING */
#define LAYOUT_CFG_DECLARE(prefix)                                          \
    void prefix##_load_from_cfg(void *setting, char *value);                \
    char *prefix##_write_to_cfg(void *setting, char *buf, int buf_len);     \
    bool prefix##_is_changed(void *setting, void *defaultval);              \
    void prefix##_set_default(void *setting, void *defaultval)
#define LAYOUT_CFG_HANDLERS(prefix, layout)                                 \
    void prefix##_load_from_cfg(void *setting, char *value)                 \
    { (void)setting; layout_parse(&(layout), value); }                      \
    char *prefix##_write_to_cfg(void *setting, char *buf, int buf_len)      \
    { (void)setting; return layout_format(&(layout), buf, buf_len); }       \
    bool prefix##_is_changed(void *setting, void *defaultval)               \
    { (void)setting; (void)defaultval;                                      \
      return !layout_is_default(&(layout)); }                               \
    void prefix##_set_default(void *setting, void *defaultval)              \
    { (void)setting; (void)defaultval; layout_reset(&(layout)); }

#endif /* MENU_LAYOUT_H */

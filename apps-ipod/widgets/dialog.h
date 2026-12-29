/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to dialog.c: the dialog_style descriptor and the frame/inset
 * helpers.
 ****************************************************************************/

/* Modal box primitive shared by the popup / yes-no / text-input dialogs.
 *
 * Two entry points, deliberately separate:
 *
 *   dialog_frame_box() - pure drawing: fill + border a centred box and return
 *                        its content viewport. No theme, no input loop. Used by
 *                        the self-closing popup (was splash) and, internally,
 *                        by dialog_run().
 *
 *   dialog_run()       - the interactive path: theme enable/undo, the
 *                        skin-flush guard, and the get_action loop. Used by the
 *                        yes-no and text-input dialogs. The flush guard lives
 *                        inside the loop so no caller can forget it.
 *
 * Theming is by properties (struct dialog_style), not a render engine: colours,
 * corner radius, border, shadow and fonts. Every colour defaults to
 * DIALOG_COLOR_INHERIT, i.e. "whatever the screen already has" - the theme's
 * colours, or an override a caller installed before drawing (the popup's
 * broken-theme fallback). So the default style reproduces the untheme
 * behaviour exactly, and a caller only names the fields it wants to change.
 */

#ifndef _GUI_DIALOG_H_
#define _GUI_DIALOG_H_

#include <stdbool.h>
#include "draw/screen_access.h"
#include "draw/viewport.h"
#include "dialog_halo.h"

struct button_mapping;

struct dialog;

/* Spacing in pixels of a 320x240 screen, scaled to this one */
#define DIALOG_PX_X(n) ((n) * LCD_WIDTH / 320)
#define DIALOG_PX_Y(n) ((n) * LCD_HEIGHT / 240)

/* Every box keeps this far from the screen's sides. A sheet -- a dialog of
 * rows or controls -- is the screen less this either side; a compact one
 * fits its content, but is never narrower than DIALOG_COMPACT_PCT of the
 * screen, so a short question does not sit in a sliver. */
#define DIALOG_EDGE         DIALOG_PX_X(12)
#define DIALOG_COMPACT_PCT  60

/* ---------------------------------------------------------------------- *
 * Style                                                                  *
 * ---------------------------------------------------------------------- */

/* A colour that resolves, at draw time, to the one the screen already carries
 * (foreground for fg/border fields, background for bg fields). */
#define DIALOG_COLOR_INHERIT ((unsigned)-1)

/* Colours that resolve, also at draw time, to the built-in screens' palette
 * (dynamic_colors_screen()): the album's while dynamic colours are running,
 * else the theme's own pair. A dialog over System Info or the EQ is therefore
 * in that screen's colours, dark or light as the album is.
 *
 * Not the same as INHERIT, which takes whatever the screen happens to carry:
 * inside a button that is the *box's* fill, so INHERIT there would give the box
 * background rather than the theme's. These are all absolute.
 *
 * FG and BG are the palette's text and ground; DIM its secondary text.
 *
 * SURFACE is the box's fill: on a dark ground the palette's surface, a little
 * lighter than the ground; on a light one the ground lifted toward white.
 *
 * TINT is SURFACE part of the way to FG: the box's hairline edge.
 *
 * WELL is SURFACE a little toward FG: an unselected button, an input field.
 *
 * ACCENT is the selection colour, the palette's accent, dimmed toward the
 * surface when neither it nor the ground has any colour in it, so a
 * white-on-black theme does not get a block of pure white. ON_ACCENT is the
 * text on it: the ground or FG, whichever reads. */
#define DIALOG_COLOR_FG        ((unsigned)-2)
#define DIALOG_COLOR_BG        ((unsigned)-3)
#define DIALOG_COLOR_ACCENT    ((unsigned)-4)
#define DIALOG_COLOR_SURFACE   ((unsigned)-5)
#define DIALOG_COLOR_ON_ACCENT ((unsigned)-6)
#define DIALOG_COLOR_TINT      ((unsigned)-7)
#define DIALOG_COLOR_WELL      ((unsigned)-8)
#define DIALOG_COLOR_DIM       ((unsigned)-9)

/* A font that resolves to the one the parent (theme) viewport already carries. */
#define DIALOG_FONT_INHERIT  (-1)

struct dialog_style
{
    /* the box itself */
    unsigned box_fg;                /* interior text and graphics           */
    unsigned box_bg;                /* interior fill                        */
    unsigned box_border_color;
    int      box_border_width;      /* 0 == borderless                      */
    int      box_radius;            /* corners; 0 == square                 */
    int      box_margin;            /* content inset inside the box         */
    int      box_font;

    /* On a colour panel a soft shadow: the box's shape blurred this far
     * either side of its edges and dropped half as far, blended over the
     * screen. On a grey panel, or with no room to keep what is under it, a
     * solid copy of the box a quarter as far down and right. */
    unsigned box_shadow_color;
    int      box_shadow_size;       /* px; 0 == no shadow                   */

    /* the button row (the yes/no and text-input dialogs share one renderer) */
    unsigned button_fg;
    unsigned button_bg;
    unsigned button_border_color;
    unsigned button_fg_selected;
    unsigned button_bg_selected;
    unsigned button_border_color_selected;
    int      button_border_width;
    int      button_border_radius;
    int      button_font;
};

/* Every colour DIALOG_COLOR_INHERIT (bar the shadow, which is black), every
 * font DIALOG_FONT_INHERIT, 1px square borders, 10px margin and no shadow:
 * driven entirely by the theme. */
void dialog_style_default(struct dialog_style *s);

/* The style used by dialogs that pass NULL to dialog_init() and by the popup -
 * i.e. the one place to restyle every dialog at once. `s` is copied; NULL
 * restores dialog_style_default(). */
void dialog_set_default_style(const struct dialog_style *s);
const struct dialog_style *dialog_get_default_style(void);

/* How much `style` takes out of the box on each side (the margin). Sizing code
 * (a measure() callback) uses this to convert a content size into a box size. */
struct dialog_insets { int left, top, right, bottom; };
void dialog_get_insets(const struct dialog_style *style,
                       struct dialog_insets *out);

/* ---------------------------------------------------------------------- *
 * Frame primitive                                                        *
 * ---------------------------------------------------------------------- */

/* Draw an opaque, bordered box into `box`, which MUST already be the active
 * viewport on `screen` (carrying the final screen-relative geometry). It is
 * left active. `box` is not re-set here because set_viewport() reloads fg/bg
 * from the viewport and would undo a caller's colour override, which is how the
 * popup's broken-theme fallback reaches DIALOG_COLOR_INHERIT.
 *
 * `content_out` is filled with the content sub-viewport: `box` inset per
 * dialog_get_insets(), i.e. by the style's margin on every side. It is NOT made
 * active and NOT flushed - the caller draws the interior into it and owns the
 * update_viewport()/flush.
 *
 * `box`'s own colour patterns are updated to the style's resolved colours (and
 * inherited by content_out), so re-setting either viewport active keeps the
 * style rather than reloading the theme's colours.
 */
void dialog_frame_box(struct screen *screen, struct viewport *box,
                      const struct dialog_style *style,
                      struct viewport *content_out);

/* Draw a labelled button at (x, y, w, h) in the active viewport's coordinates,
 * in the style's normal or selected colours. Shared by the yes/no and
 * text-input dialogs. The screen's drawmode, foreground and font are restored
 * afterwards. */
void dialog_draw_button(struct screen *screen,
                        const struct dialog_style *style,
                        int x, int y, int w, int h,
                        const char *label, bool selected);

/* The button row every dialog ends with: two buttons of equal width across
 * `width`, the one that declines on the left and the one that goes ahead on
 * the right, at `y` in the active viewport. `selected` is 0 for the left,
 * 1 for the right and -1 for neither. dialog_button_height() is the row's
 * height in the active font. */
int dialog_button_height(struct screen *screen);
void dialog_draw_button_row(struct screen *screen,
                            const struct dialog_style *style,
                            int width, int y, const char *left,
                            const char *right, int selected);

/* A style colour, DIALOG_COLOR_* included, as the box draws it; and the
 * colour a button's label takes, normal or selected. For a caller's own
 * marks inside the content viewport, on a colour screen. */
unsigned dialog_color(struct screen *screen, unsigned color);
unsigned dialog_button_text_color(struct screen *screen,
                                  const struct dialog_style *style,
                                  bool selected);

/* A well for text being typed, at (x, y, w, h) in the active viewport: the
 * box's fill a little toward its text, rounded as the buttons are. Returns
 * the viewport for the text inside it, inset by the field's padding, with
 * the well as its background so an inverse block reads on it.
 * dialog_field_height() is the well's height for one line. */
int dialog_field_height(struct screen *screen);
struct viewport dialog_draw_field(struct screen *screen,
                                  const struct dialog_style *style,
                                  int x, int y, int w, int h);

/* A compact box's width for content `content_w` wide: that plus the margins,
 * held between DIALOG_COMPACT_PCT of `screen_w` and the screen less
 * DIALOG_EDGE either side. */
int dialog_compact_width(const struct dialog_style *style, int content_w,
                         int screen_w);

/* Where the label sits. Centred is right for a Cancel/OK pair; left is right
 * for a button that is really a row of a list. */
enum dialog_button_align {
    DIALOG_BTN_CENTRE = 0,
    DIALOG_BTN_LEFT,
};

/* As above, with the three things a list row needs that a Cancel/OK pair does
 * not:
 *
 *   `align`  - see above.
 *   `icon`   - optional 1bpp bitmap drawn at the label's left, in the label's
 *              colour, with the text indented past it. NULL for none.
 *   `scroll_px` - how far the label is scrolled left, in pixels. Clamped to
 *              what actually overflows, so 0 is always "start of the text".
 *   `overflow_out` - if non-NULL, receives how many pixels the label overflows
 *              the space available to it (0 when it fits). That is the range
 *              scroll_px is clamped to, so a caller animating the text has the
 *              one number it needs.
 *
 * Scrolling is the caller's to drive, deliberately: the shared scroll engine
 * redraws asynchronously using whatever colours are current when its thread
 * runs, which on a selected row is the wrong background and text in the
 * background's colour. A dialog repaints on every pass anyway, so stepping an
 * offset there costs nothing and is the same every frame.
 *
 * The label is always clipped to the button's interior, so it can never spill
 * over the border the way a bare putsxy() does. */
void dialog_draw_button_ex(struct screen *screen,
                           const struct dialog_style *style,
                           int x, int y, int w, int h,
                           const char *label, bool selected,
                           enum dialog_button_align align,
                           const struct bitmap *icon,
                           int scroll_px, int *overflow_out);

/* A wrapped display line: a (non-terminated) slice of the source text. */
struct dialog_text_line
{
    const char *str;
    int len;
};

/* Greedy word-wrap `text` into display lines no wider than `max_width` pixels
 * in `font`, writing up to `max_lines` slices into `out` (each pointing into
 * `text`). A line break in the text ends a line, so a blank line between
 * paragraphs comes out as an empty slice; a word wider than max_width is
 * broken where it reaches the edge. Returns the number of lines written. */
int dialog_wrap_text(const char *text, int max_width, int font,
                     struct dialog_text_line *out, int max_lines);

/* ---------------------------------------------------------------------- *
 * Interactive dialog                                                     *
 * ---------------------------------------------------------------------- */

enum dialog_disposition
{
    DIALOG_CONTINUE = 0,   /* keep looping                                 */
    DIALOG_ACCEPT,         /* close: OK / yes outcome                      */
    DIALOG_CANCEL,         /* close: cancel / no outcome                   */
    DIALOG_ABORT,          /* close: system event (e.g. USB); the callback *
                            * has stashed specifics in its own `data`      */
};

struct dialog_callbacks
{
    /* Fill `box` with the desired frame geometry (screen-relative x/y/w/h) for
     * `screen`. Called before each (re)draw with the theme-enabled parent
     * viewport active, so its font is set and text metrics are valid here.
     * The height includes the heading, dialog_heading_height(). */
    void (*measure)(struct dialog *d, struct screen *s,
                    struct viewport *box, void *data);

    /* Draw the interior into `content` - the framed box's content viewport,
     * already active, inset past the style's margin and below the heading,
     * which dialog_run() draws from the title. The callback
     * owns its own sub-viewports (message block, button row, edit line, ...)
     * but not the outer padding. */
    void (*draw)(struct dialog *d, struct screen *s,
                 struct viewport *content, void *data);

    /* Handle one action - ACTION_NONE is delivered on each idle/poll timeout,
     * so timeout countdowns and expiry are handled here. Return a
     * dialog_disposition. The loop repaints the box on every pass (the
     * status-bar skin dirties the framebuffer inside get_action), so callbacks
     * just mutate state; the next redraw reflects it. */
    int  (*on_action)(struct dialog *d, int action, void *data);

    /* Optional (may be NULL): called once after the loop but before the theme
     * is undone, so a closing message can be drawn in the same theme scope
     * (e.g. the yes/no result message). */
    void (*on_close)(struct dialog *d, void *data);
};

struct dialog
{
    /* --- set by dialog_init(), read-only to callbacks --- */
    const struct dialog_callbacks *cb;
    void *data;
    int   context;              /* CONTEXT_* passed to get_action()         */
    const char *title;          /* heading and status-bar title, or NULL   */
    struct dialog_style style;  /* resolved copy; measure/draw may read it  */

    /* --- maintained by dialog_run(), readable by callbacks --- */
    struct viewport parent[NB_SCREENS]; /* theme-enabled parent per screen  */
    struct dialog_halo halo;    /* what is under its shadow and corners     */
    bool  backlight_on;         /* backlight state sampled before get_action */

    /* The get_action timeout for the NEXT pass, seeded from dialog_run()'s
     * argument. A callback may write it to change how often it is woken with
     * ACTION_NONE -- a dialog that animates something can ask for a fast tick
     * only while the animation is running, and go back to idling after. Every
     * pass costs a full repaint of the box (see dialog_run), so this is the
     * difference between animating and burning CPU. */
    int   poll_ticks;

    /* --- optional, set after dialog_init() --- */
    /* Drawn into `fb`, fb_w by fb_h, over whatever it holds, and shown by
     * present() after each repaint, instead of on the screen: for a page
     * the text viewer has turned sideways. NULL draws on the screen. */
    struct frame_buffer_t *fb;
    int   fb_w, fb_h;
    void (*present)(void);
    /* The buttons turned with it: a keymap for get_custom_action(), in
     * place of `context`. NULL reads `context`. */
    const struct button_mapping *(*keymap)(int context);
    /* Set by a box that draws the screen under it again itself once closed,
     * and so is kept within what it can draw: closing then leaves the
     * status bar alone, and the panel goes from the box to that screen in
     * one frame. */
    bool redraws_beneath;
};

/* The height the heading takes at the top of the box: the title in the
 * theme's bold UI font and a gap under it, or 0 for a dialog with no title.
 * measure() adds it to the box's height. */
int dialog_heading_height(const struct dialog *d);

/* Initialise a dialog. `title` and `style` may be NULL (NULL style == the
 * default style, see dialog_set_default_style()); `style` is copied. The struct
 * is caller-allocated (typically on the stack); treat the fields as opaque. */
void dialog_init(struct dialog *d, int context, const char *title,
                 const struct dialog_style *style,
                 const struct dialog_callbacks *cb, void *data);

/* Draw an open dialog again at once, outside its loop's own pass: for an
 * event handler that has just drawn the screen under it again. */
void dialog_redraw(struct dialog *d);

/* Enable the theme, then loop: repaint the box, inhibit the skin flush, get one
 * action (with `poll_ticks` timeout - HZ/2 for a countdown, TIMEOUT_BLOCK for
 * none), and dispatch it to on_action. Undo the theme on exit. Returns the
 * final dialog_disposition. */
int dialog_run(struct dialog *d, int poll_ticks);

/* For a built-in screen drawn whole with the theme off: while it is set, a
 * dialog opened over such a screen leaves the theme off, rather than drawing
 * the status bar and backdrop over the screen for as long as it is up */
void dialog_keep_theme_off(bool keep);

#endif /* _GUI_DIALOG_H_ */

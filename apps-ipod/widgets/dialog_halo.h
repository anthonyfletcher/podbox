/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to dialog_halo.c: what lies under a dialog's soft shadow and
 * rounded corners, kept so they can be drawn again over the same pixels.
 ****************************************************************************/

/* A soft shadow and an anti-aliased corner both blend with what is already
 * in the framebuffer. A dialog repaints itself on every pass, so drawn twice
 * over the same pixels they blend with their own last frame and darken until
 * solid. The halo is a copy of those pixels -- the band the shadow covers
 * outside the box and the four corner squares inside it -- taken once and put
 * back before each draw. Only these pixels: the box itself is opaque and
 * drawn whole every time.
 *
 * Copies live in one arena, last in first out, so a dialog opened over
 * another takes its copy above the other's and neither overwrites the other.
 * A box drawn outside dialog_run() -- the popup, the scan screen -- has no
 * open and close to mark its life, so it shares one transient copy and checks
 * the screen still shows what it drew before trusting it. */

#ifndef _DIALOG_HALO_H_
#define _DIALOG_HALO_H_

#include <stdbool.h>
#include "lcd.h"

struct screen;

struct dialog_halo
{
    struct frame_buffer_t *fb;
    int fb_w, fb_h;
    int x, y, w, h;             /* the box, in the buffer's coordinates */
    int r;                      /* the side of each corner square */
    int el, et, er, eb;         /* how far the band reaches past each side */
    int base, n;                /* its pixels' place in the arena */
    unsigned sum;               /* of the band, as last drawn */
    bool session;               /* held by an open dialog */
    bool valid;
    bool sent;                  /* the panel shows what is under the box */
};

/* The life of a dialog_run() box: open before its first draw, close after
 * its last. Closing puts back what was under the shadow, owed to the next
 * flush of the skin when `s` is given -- so the shadow leaves the panel in
 * the same frame as the box, which the screen drawn again under it takes. */
void dialog_halo_open(struct dialog_halo *h);
void dialog_halo_close(struct dialog_halo *h, struct screen *s);

/* The screen under an open box was drawn again: the next draw takes a new
 * copy rather than putting the old one back. */
void dialog_halo_forget(struct dialog_halo *h);

/* Whether `h` still holds what is under its box, so the next draw takes no
 * new copy. */
bool dialog_halo_current(const struct dialog_halo *h);

/* The shared copy for a box with no session. */
struct dialog_halo *dialog_halo_transient(void);

/* Ready `h` for a box at (x, y, w, h) in `fb`, whose shadow reaches el, et,
 * er and eb past its sides, with corner squares r across: what the last draw
 * blended is put back, and what is under a box that moved is copied. False
 * when the arena has no room, and the box is then drawn hard-edged. */
bool dialog_halo_prepare(struct dialog_halo *h, struct frame_buffer_t *fb,
                         int x, int y, int w, int hh, int r,
                         int el, int et, int er, int eb);

/* Blend a soft shadow of `color` into the halo: the box's rectangle moved
 * `dy` down, its edges blurred `blur` either side, at most `alpha` of 256. */
void dialog_halo_shadow(const struct dialog_halo *h, unsigned color,
                        int alpha, int blur, int dy);

/* Once the box is drawn: note what the band holds, and send the band to the
 * screen when `s` is given. The box is the caller's to flush. */
void dialog_halo_finish(struct dialog_halo *h, struct screen *s);

#endif /* _DIALOG_HALO_H_ */

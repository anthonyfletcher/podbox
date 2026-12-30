/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to choice_card.c: one of a list of choices, picked from a card
 * over the screen it was opened from.
 ****************************************************************************/

#ifndef _CHOICE_CARD_H_
#define _CHOICE_CARD_H_

#include <stdbool.h>

struct gui_synclist;

/* What choice_card_run() returns instead of a choice */
#define CHOICE_CANCEL (-1)
#define CHOICE_USB    (-2)

struct choice_card_ops
{
    /* The text of choice `item`, in `buf` or not */
    const char *(*name)(int item, void *data, char *buf, int len);

    /* Optional. The cursor has moved to `item`: a setting applies it here,
     * so the change is heard or seen as it is made. */
    void (*moved)(int item, void *data);

    /* Optional. An action the card has no use for. True when handled; it
     * may move *item, which the card then speaks. Unhandled, the card does
     * what a list would: volume, track skip, system events. */
    bool (*action)(int action, int *item, void *data);

    /* Optional. Speak `item`; without it the card speaks its text. */
    void (*speak)(int item, void *data);

    /* Optional. Called about once a second while the card is open, as the
     * title is drawn again; true closes the card as Menu does. */
    bool (*tick)(void *data);
};

/* Pick one of `count` choices, the cursor and a dot starting on `selected`.
 * Select keeps the choice under the cursor and returns it; Menu returns
 * CHOICE_CANCEL. `wrap` lets the wheel run from one end to the other.
 * `live_look` is for a choice that changes how lists look: the list under
 * the card is drawn again each time the cursor moves. */
int choice_card_run(const char *title, int count, int selected, bool wrap,
                    bool live_look, const struct choice_card_ops *ops,
                    void *data);

/* The list a card opened now would be over, or NULL. A screen sets it
 * around the calls that may open one and puts the previous one back, which
 * this returns. A card draws it again only while it is the last list drawn
 * and the activity is the one it was set under, so a screen opened in its
 * place is never drawn over. */
struct gui_synclist *choice_card_over(struct gui_synclist *list);

#endif /* _CHOICE_CARD_H_ */

/***************************************************************************
 * Original code from RockBox
 * was: apps/gui/yesno.h
 * Copyright (C) 2005 by Kevin Ferrare
 * GNU General Public License (version 2+)
 *
 * Interface to yesno.c: the text_message type and the yesno result enum.
 ****************************************************************************/

#ifndef _GUI_YESNO_H_
#define _GUI_YESNO_H_
#include <stdbool.h>

enum yesno_res
{
    YESNO_YES,
    YESNO_NO,
    YESNO_USB,
    YESNO_TMO,
    YESNO_CANCEL    /* Back, from gui_syncyesno_run_labels() only */
};

struct text_message
{
    const char **message_lines;
    int nb_lines;
};

/*
 * Runs the yesno asker :
 * it will display the 'main_message' question, and wait for user keypress
 * PLAY means yes, other keys means no
 *  - main_message : the question the user has to answer
 *  - yes_message : message displayed if answer is 'yes'
 *  - no_message : message displayed if answer is 'no'
 */
extern enum yesno_res gui_syncyesno_run(
                           const struct text_message * main_message,
                           const struct text_message * yes_message,
                           const struct text_message * no_message);

/* Sets SBS title for the screen. Title may be NULL. */
extern enum yesno_res gui_syncyesno_run_w_title(
                           const char *title,
                           const struct text_message * main_message,
                           const struct text_message * yes_message,
                           const struct text_message * no_message);

extern enum yesno_res gui_syncyesno_run_w_tmo(
                           int ticks, enum yesno_res tmo_default_res,
                           const char *title,
                           const struct text_message * main_message,
                           const struct text_message * yes_message,
                           const struct text_message * no_message);

/* As gui_syncyesno_run(), but a USB connection returns YESNO_USB without
 * being handled, so the caller can put its state back first and then pass
 * SYS_USB_CONNECTED to default_event_handler() itself. */
extern enum yesno_res gui_syncyesno_run_defer_usb(
                           const struct text_message * main_message);

/* As gui_syncyesno_run(), with the buttons labelled by the lang ids 'yes_id'
 * (left, YESNO_YES) and 'no_id' (right, YESNO_NO). Back is YESNO_CANCEL. */
extern enum yesno_res gui_syncyesno_run_labels(
                           const struct text_message * main_message,
                           int yes_id, int no_id);

/* As gui_syncyesno_run(), opening on No: for a question whose quick answer
 * should be the one that changes nothing. */
extern enum yesno_res gui_syncyesno_run_no_first(
                           const struct text_message * main_message);

bool yesno_pop(const char* text);
bool yesno_pop_confirm(const char* text);

#endif /* _GUI_YESNO_H_ */

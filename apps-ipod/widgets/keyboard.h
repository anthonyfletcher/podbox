/***************************************************************************
 * Original code from RockBox
 * was: apps/keyboard.h
 * Copyright (C) 2002 by Björn Stenberg
 * GNU General Public License (version 2+)
 *
 * Interface to keyboard.c.
 ****************************************************************************/
#ifndef _KEYBOARD_H
#define _KEYBOARD_H

/* Click-wheel single-line text editor, headed by `title`: what the text
 * is for, the row that opened it. Returns 0 on accept, with `buffer`
 * updated, and -1 on cancel or USB. */
int dialog_input(const char *title, char *buffer, int buflen);

#endif

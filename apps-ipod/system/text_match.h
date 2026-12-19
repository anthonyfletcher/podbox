/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to text_match.c: how a search query finds a name.
 ****************************************************************************/

#ifndef _TEXT_MATCH_H_
#define _TEXT_MATCH_H_

#include <stdbool.h>
#include "rbunicode.h"

/* Whether `query` occurs in `text`. Case does not matter, and a plain letter
 * in the query finds its accented forms in the text: "a" finds "Ä", "ss"
 * finds "ß", "ae" finds "æ". An accented letter in the query finds only
 * itself. A typed apostrophe finds U+2019 too. An empty query matches. */
bool text_match(const char *text, const char *query);

/* text_match(), where the match starts a word: "back" finds "Backlight",
 * "light" does not */
bool text_match_word(const char *text, const char *query);

/* Call `found` with each character that can stand between `before` and
 * `after` in `text`, as text_match() reads it, in lower case. The same
 * character may come more than once. */
void text_match_next(const char *text, const char *before, const char *after,
                     void (*found)(ucschar_t c, void *ctx), void *ctx);

/* A capital's lower case, or a lower-case letter's capital; 0 for anything
 * else. ASCII, Latin-1 and Latin Extended-A, which hold every wheel's
 * letters. */
ucschar_t text_lower_of(ucschar_t ch);
ucschar_t text_upper_of(ucschar_t ch);

#endif /* _TEXT_MATCH_H_ */

/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to collate.c: the order names are listed in.
 ****************************************************************************/

#ifndef _COLLATE_H_
#define _COLLATE_H_

#include <stdbool.h>
#include <stddef.h>
#include "rbunicode.h"

/* Names compared without regard to case or accents, "Álvaro" beside
 * "Alvaro"; strcasecmp() decides between two that differ only in those.
 * Letters outside Latin sort after Z, by code point. */
int collate_cmp(const char *a, const char *b);

/* collate_cmp(), with runs of digits compared by value as strnatcasecmp()
 * does: "Track 2" before "Track 10". */
int collate_natcmp(const char *a, const char *b);

/* Whether 's' starts with the 'len' bytes at 'prefix', compared as
 * collate_cmp() compares: "Ábrahám" starts with "a" */
bool collate_begins(const char *s, const char *prefix, size_t len);

/* The first letter of 's' as collate_cmp() orders it, for a jump to the next
 * letter: 'a' for both "abba" and "Ábrahám". 0 for an empty name. */
int collate_initial(const char *s);

/* U+00C0-U+017F to a lowercase base letter. Upper case stands for two
 * letters: A "ae", O "oe", S "ss", T "th", I "ij"; '-' is a symbol (the
 * multiplication and division signs). */
char collate_latin_fold(ucschar_t c);

#endif /* _COLLATE_H_ */

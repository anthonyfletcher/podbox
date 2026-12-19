/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The order names are listed in. Tags and file names are UTF-8, where an
 * accented letter is two bytes above every ASCII one, so a byte compare puts
 * "Ábrahám" after "Zappa". Here each name is read a letter at a time, Latin
 * ones lowercased and unaccented ("æ" as "ae", "ß" as "ss"), and compared
 * by those; anything else compares by its code point.
 *
 * Parts, in order: the Latin fold table, decoding a character, reading a
 * name a letter at a time, the compares.
 ****************************************************************************/

#include <ctype.h>
#include <string.h>
#include "string-extra.h"
#include "rbunicode.h"
#include "collate.h"

static const char latin_fold[] =
    "aaaaaaAceeeeiiiidnooooo-ouuuuyTS"      /* U+00C0 */
    "aaaaaaAceeeeiiiidnooooo-ouuuuyTy"      /* U+00E0 */
    "aaaaaaccccccccddddeeeeeeeeeegggg"      /* U+0100 */
    "gggghhhhiiiiiiiiiiIIjjkkklllllll"      /* U+0120 */
    "lllnnnnnnnnnooooooOOrrrrrrssssss"      /* U+0140 */
    "ssttttttuuuuuuuuuuuuwwyyyzzzzzzs";     /* U+0160 */
_Static_assert(sizeof(latin_fold) == 0x180 - 0xC0 + 1, "latin_fold size");

int collate_latin_spell(ucschar_t c, char out[2])
{
    static const char pairs[] = "AaeOoeSssTthIij";
    char f = latin_fold[c - 0xC0];
    const char *pair;

    if (f >= 'a')
    {
        out[0] = f;
        return 1;
    }
    if (f == '-')
        return 0;
    pair = strchr(pairs, f);
    out[0] = pair[1];
    out[1] = pair[2];
    return 2;
}

const unsigned char *collate_decode(const unsigned char *p, ucschar_t *u)
{
    int tail = *p >= 0xF5 ? 0 : *p >= 0xF0 ? 3 : *p >= 0xE0 ? 2
             : *p >= 0xC2 ? 1 : 0;

    for (int i = 1; i <= tail; i++)
    {
        if (!p[i])
        {
            *u = 0xFFFD;
            return p + i;
        }
        if ((p[i] & 0xC0) != 0x80)
            break;
    }
    return utf8decode(p, u);
}

/* ------------------------------------------------------------------ *
 * a letter at a time                                                 *
 * ------------------------------------------------------------------ */

struct cursor
{
    const unsigned char *p;
    const unsigned char *end;   /* where the name stops, or NULL at its NUL */
    int pending;                /* the second letter of a pair, or 0 */
};

/* The next letter of the name, folded; 0 at its end. Combining accents,
 * as a Mac writes them into file names, are passed over. */
static int next_letter(struct cursor *c)
{
    ucschar_t u;

    if (c->pending)
    {
        u = c->pending;
        c->pending = 0;
        return u;
    }
    do
    {
        if (c->p == c->end)
            return 0;
        if (*c->p < 0x80)
            return *c->p ? tolower(*c->p++) : 0;
        c->p = collate_decode(c->p, &u);
    } while (u >= 0x300 && u <= 0x36F);

    if (u >= 0xC0 && u < 0x180)
    {
        char s[2];
        int n = collate_latin_spell(u, s);

        if (n == 2)
            c->pending = s[1];
        if (n)
            return s[0];
    }
    return u;
}

/* ------------------------------------------------------------------ *
 * the compares                                                       *
 * ------------------------------------------------------------------ */

/* Two runs of digits by value, as strnatcmp() has them: a run starting with
 * '0' is a fraction, compared digit by digit from the left; otherwise the
 * longer run is the larger number, and the first difference decides
 * between two of a length. */
static int compare_digits(const unsigned char *a, const unsigned char *b)
{
    int bias = 0;

    if (*a == '0' || *b == '0')
    {
        for (;; a++, b++)
        {
            if (!isdigit(*a) && !isdigit(*b))
                return 0;
            if (!isdigit(*a))
                return -1;
            if (!isdigit(*b))
                return 1;
            if (*a != *b)
                return *a < *b ? -1 : 1;
        }
    }
    for (;; a++, b++)
    {
        if (!isdigit(*a) && !isdigit(*b))
            return bias;
        if (!isdigit(*a))
            return -1;
        if (!isdigit(*b))
            return 1;
        if (!bias && *a != *b)
            bias = *a < *b ? -1 : 1;
    }
}

/* Past any combining accents at 'p', U+0300 to U+036F */
static const unsigned char *skip_accents(const unsigned char *p)
{
    while ((p[0] == 0xCC && p[1] >= 0x80 && p[1] <= 0xBF)
           || (p[0] == 0xCD && p[1] >= 0x80 && p[1] <= 0xAF))
        p += 2;
    return p;
}

static int compare(const char *a, const char *b, bool natural)
{
    struct cursor ca = { (const unsigned char *)a, NULL, 0 };
    struct cursor cb = { (const unsigned char *)b, NULL, 0 };

    for (;;)
    {
        if (natural && !ca.pending && !cb.pending)
        {
            ca.p = skip_accents(ca.p);
            cb.p = skip_accents(cb.p);
            if (isdigit(*ca.p) && isdigit(*cb.p))
            {
                int res = compare_digits(ca.p, cb.p);

                if (res)
                    return res;
            }
        }

        int la = next_letter(&ca), lb = next_letter(&cb);

        if (!la && !lb)
            return strcasecmp(a, b);
        /* A dot before any letter, so "Song.mp3" lists before
         * "Song (Live).mp3", as strnatcasecmp() has it */
        if (natural && la == '.')
            la = 1;
        if (natural && lb == '.')
            lb = 1;
        if (la != lb)
            return la < lb ? -1 : 1;
    }
}

int collate_cmp(const char *a, const char *b)
{
    return compare(a, b, false);
}

int collate_natcmp(const char *a, const char *b)
{
    return compare(a, b, true);
}

bool collate_begins(const char *s, const char *prefix, size_t len)
{
    struct cursor cs = { (const unsigned char *)s, NULL, 0 };
    struct cursor cp = { (const unsigned char *)prefix,
                         (const unsigned char *)prefix + len, 0 };

    for (;;)
    {
        int lp = next_letter(&cp);

        if (!lp)
            return true;
        if (next_letter(&cs) != lp)
            return false;
    }
}

int collate_initial(const char *s)
{
    struct cursor c = { (const unsigned char *)s, NULL, 0 };

    return next_letter(&c);
}

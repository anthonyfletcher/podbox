/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * How a search query finds a name: the comparison every search box makes,
 * and the one Restrict Letters reads the next letters out of. The query is
 * read in lower case, and each letter of the name is offered to it as
 * itself, lowered, and as each way it can be spelled in plain letters: an
 * accented letter without its accents, kana in romaji, Hangul in Revised
 * Romanization and a Chinese character in pinyin, these last three also by
 * their first letter alone. So a wheel of A to Z reaches every name.
 *
 * A letter with several spellings is a choice the query can take any way
 * through; the walk keeps its choices on a stack of its own, not the
 * thread's, and backs up to the latest when a way fails.
 *
 * Parts, in order: case, the spellings, the walk, the searches.
 ****************************************************************************/

#include <ctype.h>
#include <stdbool.h>
#include <string.h>
#include "rbunicode.h"
#include "system/collate.h"
#include "text_pinyin.h"
#include "text_match.h"

/* Bounds a query's letters; every search box holds fewer */
#define QUERY_MAX   40
/* Choices one walk can stand on at once: one per letter of the query, and
 * a few for letters that pass without one */
#define CHOICES_MAX 48
#define ALTS_MAX    6
#define ALT_LEN     10

/* ---- case --------------------------------------------------------------- */

/* Latin Extended-A pairs a capital with the next code point, the capital
 * odd from U+0139 to U+0148 and from U+0179, even elsewhere; these few
 * have no partner there */
static bool ext_a_paired(ucschar_t ch)
{
    return ch >= 0x100 && ch <= 0x17e && ch != 0x130 && ch != 0x131
           && ch != 0x138 && ch != 0x149 && ch != 0x178;
}

static bool ext_a_capital(ucschar_t ch)
{
    bool odd = (ch >= 0x139 && ch <= 0x148) || ch >= 0x179;
    return (ch & 1) == (odd ? 1u : 0u);
}

ucschar_t text_lower_of(ucschar_t ch)
{
    if ((ch >= 'A' && ch <= 'Z') || (ch >= 0xc0 && ch <= 0xde && ch != 0xd7))
        return ch + 0x20;
    if (ch == 0x178)
        return 0xff;
    if (ext_a_paired(ch) && ext_a_capital(ch))
        return ch + 1;
    return 0;
}

ucschar_t text_upper_of(ucschar_t ch)
{
    if ((ch >= 'a' && ch <= 'z') || (ch >= 0xe0 && ch <= 0xfe && ch != 0xf7))
        return ch - 0x20;
    if (ch == 0xff)
        return 0x178;
    if (ext_a_paired(ch) && !ext_a_capital(ch))
        return ch - 1;
    return 0;
}

static ucschar_t lower(ucschar_t ch)
{
    ucschar_t low = text_lower_of(ch);

    return low ? low : ch;
}

/* ---- the spellings ------------------------------------------------------ */

/* A letter of the name and the ways it can be typed: as itself, and as
 * each spelling, of which an empty one passes over it without typing */
struct alts
{
    const unsigned char *next;  /* the letter after */
    ucschar_t self;
    int n;
    char s[ALTS_MAX][ALT_LEN];
};

static void add(struct alts *a, const char *s, int len)
{
    if (a->n == ALTS_MAX || len >= ALT_LEN)
        return;
    for (int i = 0; i < a->n; i++)
        if ((int)strlen(a->s[i]) == len && !strncmp(a->s[i], s, len))
            return;
    memcpy(a->s[a->n], s, len);
    a->s[a->n++][len] = '\0';
}

/* Each spelling in a '/'-separated list */
static void add_list(struct alts *a, const char *list)
{
    while (*list)
    {
        const char *end = strchr(list, '/');
        int len = end ? end - list : (int)strlen(list);

        add(a, list, len);
        list += len + (end != NULL);
    }
}

/* What a Latin letter is with its accents off, as collate.c folds it */
static void latin(struct alts *a, ucschar_t c)
{
    char s[2];
    int n = collate_latin_spell(c, s);

    if (n)
        add(a, s, n);
}

/* Hiragana from U+3041, in Hepburn, then Kunrei where that differs */
static const char *const kana[] = {
    "a", "a", "i", "i", "u", "u", "e", "e", "o", "o",                 /* 3041 */
    "ka", "ga", "ki", "gi", "ku", "gu", "ke", "ge", "ko", "go",
    "sa", "za", "shi/si", "ji/zi", "su", "zu", "se", "ze", "so", "zo",
    "ta", "da", "chi/ti", "ji/di", "", "tsu/tu", "zu/du", "te", "de",
    "to", "do",
    "na", "ni", "nu", "ne", "no",
    "ha", "ba", "pa", "hi", "bi", "pi", "fu/hu", "bu", "pu", "he", "be",
    "pe", "ho", "bo", "po",
    "ma", "mi", "mu", "me", "mo",
    "ya", "ya", "yu", "yu", "yo", "yo",
    "ra", "ri", "ru", "re", "ro",
    "wa", "wa", "i", "e", "o/wo", "n", "vu", "ka", "ke",              /* 3096 */
};
#define KANA_FIRST 0x3041
#define KANA_LAST  0x3096
_Static_assert(sizeof(kana) / sizeof(kana[0]) == KANA_LAST - KANA_FIRST + 1,
               "kana size");
#define KANA_SMALL_TSU 0x3063

/* The hiragana a kana is, or 0: katakana are the same sounds 0x60 on */
static ucschar_t hiragana(ucschar_t c)
{
    if (c >= 0x30a1 && c <= 0x30f6)
        c -= 0x60;
    return c >= KANA_FIRST && c <= KANA_LAST ? c : 0;
}

/* Small ya, yu and yo join the kana before them: "kya", not "kiya" */
static bool small_y(ucschar_t h)
{
    return h == 0x3083 || h == 0x3085 || h == 0x3087;
}

/* Small vowels do the same in borrowed words: "fa", "ti" */
static bool small_vowel(ucschar_t h)
{
    return h == 0x3041 || h == 0x3043 || h == 0x3045 || h == 0x3047
           || h == 0x3049;
}

static void kana_spell(struct alts *a, ucschar_t h)
{
    const char *r = kana[h - KANA_FIRST];
    ucschar_t after = 0;

    if (*a->next)
    {
        collate_decode(a->next, &after);
        after = hiragana(after);
    }
    if (h == KANA_SMALL_TSU)
    {
        /* doubles the sound after it, as each spelling of it starts:
         * "kitte", "mattya", "maccha", and "matcha" before a "ch" */
        if (after && after != KANA_SMALL_TSU)
        {
            const char *list = kana[after - KANA_FIRST];

            for (const char *s = list; *s; s++)
                if (s == list || s[-1] == '/')
                {
                    add(a, s, 1);
                    if (!strncmp(s, "ch", 2))
                        add(a, "t", 1);
                }
        }
        add(a, "", 0);
        return;
    }
    add_list(a, r);
    if (small_y(h))
        add(a, r + 1, 1);       /* after sh, ch and j: "sha", "cho" */
    for (int i = 0, end = a->n; i < end; i++)
    {
        int len = strlen(a->s[i]);

        if (len > 1 && ((small_y(after) && a->s[i][len - 1] == 'i')
                        || small_vowel(after)))
            add(a, a->s[i], len - 1);
    }
    add(a, r, 1);
}

/* Hangul syllables from U+AC00, as initial, vowel and final; a second
 * spelling is the one names are often written with ("Kim" for "Gim") */
static const char *const hangul_initial[19] = {
    "g/k", "kk", "n", "d/t", "tt", "r/l", "m", "b/p", "pp", "s", "ss", "",
    "j", "jj", "ch", "k", "t", "p", "h",
};
static const char *const hangul_vowel[21] = {
    "a", "ae", "ya", "yae", "eo", "e", "yeo", "ye", "o", "wa", "wae", "oe",
    "yo", "u", "wo", "we", "wi", "yu", "eu", "ui", "i",
};
static const char *const hangul_final[28] = {
    "", "k/g", "k", "k", "n", "n", "n", "t/d", "l", "k", "m", "l", "l", "l",
    "p", "l", "m", "p/b", "p", "t/s", "t", "ng", "t", "t", "k", "t", "p",
    "t",
};

/* The first or second spelling of a '/'-separated pair, and its length */
static const char *pick(const char *list, int which, int *len)
{
    const char *slash = strchr(list, '/');

    if (which && slash)
        list = slash + 1;
    else if (which)
        return NULL;
    *len = (!which && slash) ? slash - list : (int)strlen(list);
    return list;
}

static void hangul_spell(struct alts *a, ucschar_t c)
{
    int s = c - 0xac00;
    const char *v = hangul_vowel[(s % 588) / 28];
    int vl = strlen(v);

    for (int i = 0; i < 2; i++)
        for (int f = 0; f < 2; f++)
        {
            int il, fl;
            const char *ini = pick(hangul_initial[s / 588], i, &il);
            const char *fin = pick(hangul_final[s % 28], f, &fl);
            char buf[ALT_LEN];

            if (!ini || !fin)
                continue;
            memcpy(buf, ini, il);
            memcpy(buf + il, v, vl);
            memcpy(buf + il + vl, fin, fl);
            add(a, buf, il + vl + fl);
        }
    for (int i = 0, end = a->n; i < end; i++)
        add(a, a->s[i], 1);
}

/* A character's second reading, as an index into pinyin_syllables; 0 for
 * one with none */
static int pinyin_second_of(ucschar_t c)
{
    int lo = 0, hi = pinyin_second_count;

    c -= PINYIN_FIRST;
    while (lo < hi)
    {
        int mid = (lo + hi) / 2;

        if (pinyin_second[mid][0] == c)
            return pinyin_second[mid][1];
        if (pinyin_second[mid][0] < c)
            lo = mid + 1;
        else
            hi = mid;
    }
    return 0;
}

static void pinyin_reading(struct alts *a, const char *r)
{
    int len = strlen(r);
    const char *v = strchr(r, 'v');

    add(a, r, len);
    if (v)
    {
        /* u-umlaut, typed v, is as often typed u */
        char buf[ALT_LEN];

        memcpy(buf, r, len);
        buf[v - r] = 'u';
        add(a, buf, len);
    }
}

static void pinyin_spell(struct alts *a, ucschar_t c)
{
    const char *r = pinyin_syllables[pinyin_of[c - PINYIN_FIRST]];
    const char *r2 = pinyin_syllables[pinyin_second_of(c)];

    if (!*r)
        return;
    pinyin_reading(a, r);
    if (*r2)
        pinyin_reading(a, r2);
    add(a, r, 1);
    if (*r2)
        add(a, r2, 1);
}

/* The letter at `t` (not ASCII) and its spellings */
static void spell(const unsigned char *t, struct alts *a)
{
    ucschar_t c, h;

    a->next = collate_decode(t, &c);
    a->self = lower(c);
    a->n = 0;
    if (c >= 0xc0 && c < 0x180)
        latin(a, c);
    else if (c >= 0x300 && c <= 0x36f)
        add(a, "", 0);                        /* a combining accent */
    else if (c == 0x2019)
        add(a, "'", 1);
    else if (c >= 0xff01 && c <= 0xff5e)
    {
        char ascii = tolower(c - 0xfee0);     /* fullwidth forms */

        add(a, &ascii, 1);
    }
    else if ((h = hiragana(c)))
        kana_spell(a, h);
    else if (c == 0x30fc)
        add_list(a, "/-");                    /* the long-vowel mark */
    else if (c >= 0xac00 && c <= 0xd7a3)
        hangul_spell(a, c);
    else if (c >= PINYIN_FIRST && c <= PINYIN_LAST)
        pinyin_spell(a, c);
}

/* ---- the walk ----------------------------------------------------------- */

/* A place in a name: the next letter, and what is left of the spelling of
 * the last one when the query has stopped inside it */
struct pos
{
    const unsigned char *t;
    const char *rest;
};

struct choice
{
    struct alts a;
    int qi;         /* the query letter it was reached at */
    int tried;      /* -1 for the letter itself, then each spelling */
};

/* Two, because Restrict Letters walks what follows the bar from each place
 * the text before it reaches */
static struct choice choices[2][CHOICES_MAX];

/* The query's letters, lowered; at most QUERY_MAX of them */
static int read_query(const char *s, ucschar_t *q)
{
    const unsigned char *p = (const unsigned char *)s;
    int n = 0;

    while (*p && n < QUERY_MAX)
    {
        ucschar_t c;

        p = collate_decode(p, &c);
        q[n++] = lower(c);
    }
    return n;
}

/* Follow `q` through the name from `p` every way it goes, calling `end` at
 * each place it finishes until `end` says to stop; whether one did */
static bool walk(struct choice *stack, struct pos p, const ucschar_t *q,
                 int n, bool (*end)(struct pos p, void *ctx), void *ctx)
{
    int sp = 0, qi = 0;

    for (;;)
    {
        bool ok = true;

        /* as far as there is only one way */
        while (qi < n)
        {
            if (p.rest && *p.rest)
            {
                if ((unsigned char)*p.rest++ != q[qi++])
                    ok = false;
            }
            else if (!*p.t || *p.t >= 0x80)
                break;
            else if ((ucschar_t)tolower(*p.t++) != q[qi++])
                ok = false;
            if (!ok)
                break;
        }
        if (ok && qi == n)
        {
            if (end(p, ctx))
                return true;
            ok = false;
        }
        if (ok && (!*p.t || sp == CHOICES_MAX))
            ok = false;
        if (ok)
        {
            spell(p.t, &stack[sp].a);
            stack[sp].qi = qi;
            stack[sp].tried = -2;
            sp++;
        }

        /* the next way out of the latest choice, backing up past spent
         * ones */
        for (;;)
        {
            struct choice *c;

            if (sp == 0)
                return false;
            c = &stack[sp - 1];
            if (++c->tried == -1)
            {
                if (c->a.self != q[c->qi])
                    continue;
                p = (struct pos){ c->a.next, NULL };
                qi = c->qi + 1;
                break;
            }
            if (c->tried == c->a.n)
            {
                sp--;
                continue;
            }
            if (!c->a.s[c->tried][0])
            {
                p = (struct pos){ c->a.next, NULL };
                qi = c->qi;
                break;
            }
            if ((unsigned char)c->a.s[c->tried][0] == q[c->qi])
            {
                p = (struct pos){ c->a.next, c->a.s[c->tried] + 1 };
                qi = c->qi + 1;
                break;
            }
        }
    }
}

static bool stop(struct pos p, void *ctx)
{
    (void)p;
    (void)ctx;
    return true;
}

/* ---- the searches ------------------------------------------------------- */

static bool find(const char *text, const char *query, bool word)
{
    static ucschar_t q[QUERY_MAX];
    int n = read_query(query, q);
    bool start = true;

    for (const unsigned char *t = (const unsigned char *)text;; t++)
    {
        if ((*t & 0xc0) == 0x80)
            continue;           /* inside a letter: nothing starts here */
        /* an ASCII letter that is not the first typed starts nothing, and
         * is most of most names: not worth a walk */
        if ((!word || start)
            && (*t >= 0x80 || !n || (ucschar_t)tolower(*t) == q[0])
            && walk(choices[0], (struct pos){ t, NULL }, q, n, stop, NULL))
            return true;
        if (!*t)
            return false;
        /* Kana, Hangul and Chinese, led by 0xe3 to 0xed, are written
         * without spaces, so a word starts after any of them */
        start = *t < 0x80 ? !isalnum(*t) : *t >= 0xe3 && *t <= 0xed;
    }
}

bool text_match(const char *text, const char *query)
{
    return find(text, query, false);
}

bool text_match_word(const char *text, const char *query)
{
    return find(text, query, true);
}

struct next
{
    const ucschar_t *after;
    int an;
    void (*found)(ucschar_t c, void *ctx);
    void *ctx;
};

/* `c` where it is followed by the text after the bar */
static void offer(struct next *x, ucschar_t c, struct pos p)
{
    if (walk(choices[1], p, x->after, x->an, stop, NULL))
        x->found(c, x->ctx);
}

/* The letters that can be typed at `p`; `depth` bounds the letters passed
 * over without typing */
static void letters_at(struct next *x, struct pos p, int depth)
{
    struct alts a;

    if (p.rest && *p.rest)
    {
        offer(x, (unsigned char)*p.rest, (struct pos){ p.t, p.rest + 1 });
        return;
    }
    if (!*p.t)
        return;
    if (*p.t < 0x80)
    {
        offer(x, tolower(*p.t), (struct pos){ p.t + 1, NULL });
        return;
    }
    spell(p.t, &a);
    offer(x, a.self, (struct pos){ a.next, NULL });
    for (int i = 0; i < a.n; i++)
    {
        if (a.s[i][0])
            offer(x, (unsigned char)a.s[i][0],
                  (struct pos){ a.next, a.s[i] + 1 });
        else if (depth < 4)
            letters_at(x, (struct pos){ a.next, NULL }, depth + 1);
    }
}

static bool at_bar(struct pos p, void *ctx)
{
    letters_at(ctx, p, 0);
    return false;               /* every way, for every letter */
}

void text_match_next(const char *text, const char *before, const char *after,
                     void (*found)(ucschar_t c, void *ctx), void *ctx)
{
    static ucschar_t b[QUERY_MAX], a[QUERY_MAX];
    struct next x = { a, read_query(after, a), found, ctx };
    int bn = read_query(before, b);

    for (const unsigned char *t = (const unsigned char *)text; *t; t++)
        if ((*t & 0xc0) != 0x80)
            walk(choices[0], (struct pos){ t, NULL }, b, bn, at_bar, &x);
}

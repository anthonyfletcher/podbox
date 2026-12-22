/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * What a video is (video_class.h). The tags win where there are any; a file
 * that has none is placed by its folders, which a library laid out as
 *
 *     Movies/Title (Year).m4v
 *     TV Shows/Show/Season 1/Show S01E02 Title.m4v
 *
 * places completely, and by its name, which numbers an episode as S01E02,
 * S1.E2 or 1x02 (never 1920x1080) and gives a movie its year as "(2001)".
 * The rules follow ProkBox5g's vclass_core.c.
 *
 * Parts: names, folders, the classes.
 ****************************************************************************/
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "video_class.h"

/* ---- Names ------------------------------------------------------------- */

/* A part of the path, not terminated */
struct span
{
    const char *s;
    size_t n;
};

static int lower(int c)
{
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static bool is_digit(int c)
{
    return c >= '0' && c <= '9';
}

static bool is_alnum(int c)
{
    return is_digit(c) || (lower(c) >= 'a' && lower(c) <= 'z') || c >= 0x80;
}

/* The span is the word, ignoring case */
static bool span_is(struct span sp, const char *word)
{
    size_t n = strlen(word);

    if (sp.n != n)
        return false;
    for (size_t i = 0; i < n; i++)
        if (lower((unsigned char)sp.s[i]) != word[i])
            return false;
    return true;
}

/* Up to `most` digits at s[*i], as a number; -1 when there are none or
 * more than that */
static int digits(const char *s, size_t n, size_t *i, int most)
{
    int v = 0, count = 0;

    while (*i < n && is_digit((unsigned char)s[*i]))
    {
        if (++count > most)
            return -1;
        v = v * 10 + s[(*i)++] - '0';
    }
    return count ? v : -1;
}

/* The text with dots and underscores as spaces, runs of spaces as one, and
 * spaces, dashes and dots trimmed from both ends */
static void clean(char *dst, size_t size, struct span sp)
{
    size_t o = 0;
    bool space = false;

    while (sp.n && strchr(" -._", sp.s[sp.n - 1]))
        sp.n--;
    while (sp.n && strchr(" -._", sp.s[0]))
    {
        sp.s++;
        sp.n--;
    }
    for (size_t i = 0; i < sp.n && o + 1 < size; i++)
    {
        char c = sp.s[i] == '.' || sp.s[i] == '_' ? ' ' : sp.s[i];

        if (c == ' ' && space)
            continue;
        space = c == ' ';
        dst[o++] = c;
    }
    dst[o] = '\0';
}

static void copy(char *dst, size_t size, const char *src)
{
    snprintf(dst, size, "%s", src ? src : "");
}

/* An episode in a name: S01E02, S1.E2, s01_e02, or 1x02; the season and
 * episode, and where the pattern starts and ends */
static bool episode_pattern(struct span st, int *season, int *episode,
                            size_t *at, size_t *end)
{
    for (size_t i = 0; i < st.n; i++)
    {
        size_t j = i;
        int s, e;

        if (i && is_alnum((unsigned char)st.s[i - 1]))
            continue;
        if (lower((unsigned char)st.s[i]) == 's')
        {
            j++;
            if ((s = digits(st.s, st.n, &j, 2)) < 0)
                continue;
            if (j < st.n && strchr(" ._-", st.s[j]))
                j++;
            if (j >= st.n || lower((unsigned char)st.s[j]) != 'e')
                continue;
            j++;
        }
        else
        {
            if ((s = digits(st.s, st.n, &j, 2)) < 0 || j >= st.n ||
                lower((unsigned char)st.s[j]) != 'x')
                continue;
            j++;
            if (j + 1 >= st.n || !is_digit((unsigned char)st.s[j + 1]))
                continue;
        }
        if ((e = digits(st.s, st.n, &j, 3)) < 0 ||
            (j < st.n && is_alnum((unsigned char)st.s[j])))
            continue;
        *season = s;
        *episode = e;
        *at = i;
        *end = j;
        return true;
    }
    return false;
}

/* A name's year in brackets at its end, "(2001)" or "[2001]", taken off */
static int name_year(struct span *st)
{
    size_t n = st->n;
    int year = 0;

    while (n && st->s[n - 1] == ' ')
        n--;
    if (n < 6 || (st->s[n - 1] != ')' && st->s[n - 1] != ']') ||
        (st->s[n - 6] != '(' && st->s[n - 6] != '['))
        return 0;
    for (size_t i = n - 5; i < n - 1; i++)
    {
        if (!is_digit((unsigned char)st->s[i]))
            return 0;
        year = year * 10 + st->s[i] - '0';
    }
    if (year < 1880 || year > 2200)
        return 0;
    st->n = n - 6;
    return year;
}

/* ---- Folders ----------------------------------------------------------- */

#define MAX_DIRS 16

/* The path's folders, outermost first, and its file name without the
 * extension */
struct place
{
    struct span dir[MAX_DIRS];
    int ndirs;
    struct span stem;
};

static void split(const char *path, struct place *p)
{
    const char *s = path, *slash, *dot;

    p->ndirs = 0;
    while ((slash = strchr(s, '/')) != NULL)
    {
        if (slash > s && p->ndirs < MAX_DIRS)
        {
            p->dir[p->ndirs].s = s;
            p->dir[p->ndirs++].n = slash - s;
        }
        s = slash + 1;
    }
    dot = strrchr(s, '.');
    p->stem.s = s;
    p->stem.n = dot && dot > s ? (size_t)(dot - s) : strlen(s);
}

/* Season 2, Series 02, S2: the number; 0 when not a season folder */
static int season_folder(struct span sp)
{
    static const char *const words[] = { "season", "series", "s" };

    for (unsigned w = 0; w < sizeof(words) / sizeof(words[0]); w++)
    {
        size_t n = strlen(words[w]), i;
        int v;

        if (sp.n <= n)
            continue;
        for (i = 0; i < n; i++)
            if (lower((unsigned char)sp.s[i]) != words[w][i])
                break;
        if (i < n)
            continue;
        while (i < sp.n && sp.s[i] == ' ')
            i++;
        v = digits(sp.s, sp.n, &i, 2);
        if (v > 0 && i == sp.n)
            return v;
    }
    return 0;
}

/* The innermost folder that is one of the words, or -1 */
static int folder_named(const struct place *p, const char *const *words)
{
    for (int i = p->ndirs - 1; i >= 0; i--)
        for (int w = 0; words[w]; w++)
            if (span_is(p->dir[i], words[w]))
                return i;
    return -1;
}

/* A folder holding videos of every kind, which names no show */
static const char *const video_words[] = { "videos", "video", NULL };
static const char *const tv_words[] = { "tv shows", "tv", "series", NULL };
static const char *const music_words[] = { "music videos", NULL };
static const char *const podcast_words[] =
    { "podcasts", "video podcasts", NULL };

/* ---- The classes ------------------------------------------------------- */

static enum video_kind kind_of(const struct video_class_in *in,
                               const struct place *p, bool pattern,
                               int season_dir)
{
    switch (in->stik)
    {
        case 6:
            return VIDEO_KIND_MUSIC;
        case 9:
            return VIDEO_KIND_MOVIE;
        case 10:
            return VIDEO_KIND_TV;
        case 21:
            return VIDEO_KIND_PODCAST;
    }
    if (folder_named(p, podcast_words) >= 0)
        return VIDEO_KIND_PODCAST;
    if (folder_named(p, music_words) >= 0)
        return VIDEO_KIND_MUSIC;
    if ((in->tv_show && *in->tv_show) || folder_named(p, tv_words) >= 0 ||
        season_dir >= 0 || pattern)
        return VIDEO_KIND_TV;
    return VIDEO_KIND_MOVIE;
}

static void tv(const struct video_class_in *in, const struct place *p,
               struct video_class_out *out, int season_dir, int season_n,
               bool pattern, int pat_s, int pat_e, size_t at, size_t end)
{
    int tv_dir = folder_named(p, tv_words);
    struct span rest = p->stem;

    /* the show: the tag; the folder holding the season folder; the folder
     * inside TV Shows; the name before the episode; the parent folder */
    if (in->tv_show && *in->tv_show)
        copy(out->show, sizeof(out->show), in->tv_show);
    else if (season_dir > 0 && season_dir - 1 != tv_dir)
        clean(out->show, sizeof(out->show), p->dir[season_dir - 1]);
    else if (tv_dir >= 0 && tv_dir + 1 < p->ndirs)
        clean(out->show, sizeof(out->show), p->dir[tv_dir + 1]);
    else if (pattern && at > 0)
        clean(out->show, sizeof(out->show),
              (struct span){ p->stem.s, at });
    else if (p->ndirs > 0 && folder_named(p, video_words) != p->ndirs - 1)
        clean(out->show, sizeof(out->show), p->dir[p->ndirs - 1]);

    out->season = in->tv_season > 0 ? in->tv_season
                : pattern ? pat_s
                : season_n > 0 ? season_n : 1;
    if (out->season <= 0)
        out->season = 1;

    /* the episode: the tag; the pattern; a leading number, "02 - Title" */
    if (pattern)
    {
        rest.s += end;
        rest.n -= end;
    }
    if (in->tv_episode > 0)
        out->episode = in->tv_episode;
    else if (pattern)
        out->episode = pat_e;
    else
    {
        size_t i = 0;
        int n = digits(rest.s, rest.n, &i, 3);

        if (n > 0 && (i == rest.n || !is_alnum((unsigned char)rest.s[i])))
        {
            out->episode = n;
            rest.s += i;
            rest.n -= i;
        }
    }

    if (in->title && *in->title)
        copy(out->title, sizeof(out->title), in->title);
    else
        clean(out->title, sizeof(out->title), rest);
}

void video_class(const struct video_class_in *in, struct video_class_out *out)
{
    struct place p;
    int season_dir = -1, season_n = 0, pat_s = 0, pat_e = 0;
    size_t at = 0, end = 0;
    bool pattern;

    memset(out, 0, sizeof(*out));
    split(in->path, &p);
    for (int i = p.ndirs - 1; i >= 0 && season_dir < 0; i--)
        if ((season_n = season_folder(p.dir[i])) > 0)
            season_dir = i;
    pattern = episode_pattern(p.stem, &pat_s, &pat_e, &at, &end);
    out->kind = kind_of(in, &p, pattern, season_dir);
    out->year = in->year;

    switch (out->kind)
    {
        case VIDEO_KIND_TV:
            tv(in, &p, out, season_dir, season_n, pattern, pat_s, pat_e,
               at, end);
            break;

        case VIDEO_KIND_PODCAST:
            if (in->album && *in->album)
                copy(out->show, sizeof(out->show), in->album);
            else if (in->tv_show && *in->tv_show)
                copy(out->show, sizeof(out->show), in->tv_show);
            else if (p.ndirs > 0)
                clean(out->show, sizeof(out->show), p.dir[p.ndirs - 1]);
            if (in->title && *in->title)
                copy(out->title, sizeof(out->title), in->title);
            else
                clean(out->title, sizeof(out->title), p.stem);
            break;

        case VIDEO_KIND_MUSIC:
        {
            /* untagged: "Artist - Title" */
            const char *dash = NULL;

            for (size_t i = 0; i + 3 <= p.stem.n && !dash; i++)
                if (!memcmp(p.stem.s + i, " - ", 3))
                    dash = p.stem.s + i;
            if (in->artist && *in->artist)
                copy(out->artist, sizeof(out->artist), in->artist);
            else if (dash)
                clean(out->artist, sizeof(out->artist),
                      (struct span){ p.stem.s, dash - p.stem.s });
            if (in->title && *in->title)
                copy(out->title, sizeof(out->title), in->title);
            else if (dash)
                clean(out->title, sizeof(out->title),
                      (struct span){ dash + 3,
                                     p.stem.n - (dash + 3 - p.stem.s) });
            else
                clean(out->title, sizeof(out->title), p.stem);
            break;
        }

        default:
        {
            struct span stem = p.stem;
            int year = name_year(&stem);

            if (!out->year)
                out->year = year;
            if (in->title && *in->title)
                copy(out->title, sizeof(out->title), in->title);
            else
                clean(out->title, sizeof(out->title), stem);
            break;
        }
    }
}

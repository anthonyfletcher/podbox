/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Which of the library's genres name spoken word rather than music.
 *
 * The genre is the whole of the evidence. A file's media type reaches it too,
 * written into the genre as the tags are read (lib/rbcodec's media_kind.c),
 * so a book tagged as music is music here, and retagging is the fix.
 * Neither the track length nor the title is read. Both look like an audiobook
 * often enough to be tempting and are shared with live sets, DJ mixes and
 * anything whose movements are called "Part II".
 *
 * Genre is unique-valued in the database (TAGCACHE_UNIQUE_TAGS), so a track's
 * index entry holds the *seek* of its genre's single entry in the genre tag
 * file. That is what keeps this cheap. The strings are matched once, over the
 * hundred-odd distinct genres a library has, and what is kept is runs of
 * their seeks; asking about a track is then a walk of that short array with
 * no string work at all, and it costs the same whether or not the database is
 * in RAM.
 *
 * Books and podcasts are each kept apart from the music by a setting of their
 * own, Segregate Audiobooks and Segregate Podcasts. A kind left in is music
 * to every list that hides spoken word.
 *
 * Parts, in order:
 *   - the genre names, and matching one
 *   - the seek table, and reading it out of the database
 *   - which kinds are kept apart
 *   - the albums and artists that are books, for the lists that hide them
 ****************************************************************************/

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "config.h"
#include "system.h"           /* ARRAYLEN */
#include "logf.h"
#include "string-extra.h"
#include "database/tagcache.h"
#include "database/db_spoken.h"
#include "settings/settings.h"

/* ------------------------------------------------------------------ *
 * the genre names                                                    *
 * ------------------------------------------------------------------ */

/* Long enough to mean only one thing wherever they appear, so a genre that
 * merely contains one counts. This is what catches the compounds people
 * actually write -- "Audiobooks", "Audiobook/Fiction", "Spoken Word & Poetry".
 */
static const char * const contained_names[] = {
    "audiobook",
    "audio book",
    "spoken word",
    NULL
};

/* Short and shared with music, so only a genre that is exactly one of these
 * counts. Containment on "book" would take "Bookends" with it. */
static const char * const exact_names[] = {
    "book",
    "books",
    "spoken",
    "speech",
    "non-music",
    "nonmusic",
    "podcast",
    "podcasts",
    NULL
};

/* Spoken word, but not a book: the shelf's states leave these out. Each also
 * counts with a genre after it, "Podcast/News", which is how a podcast's
 * media type is written into its genre. */
static const char * const podcast_names[] = {
    "podcast",
    "podcasts",
    NULL
};

bool db_spoken_is_podcast_genre(const char *genre)
{
    int i;

    if (!genre)
        return false;

    for (i = 0; podcast_names[i]; i++)
    {
        size_t len = strlen(podcast_names[i]);

        if (!strncasecmp(genre, podcast_names[i], len)
            && (genre[len] == '\0' || genre[len] == '/'))
            return true;
    }

    return false;
}

bool db_spoken_is_book_genre(const char *genre)
{
    return db_spoken_is_spoken_genre(genre)
           && !db_spoken_is_podcast_genre(genre);
}

bool db_spoken_is_spoken_genre(const char *genre)
{
    int i;

    if (!genre || !*genre)
        return false;

    for (i = 0; contained_names[i]; i++)
    {
        if (strcasestr(genre, contained_names[i]))
            return true;
    }

    for (i = 0; exact_names[i]; i++)
    {
        if (!strcasecmp(genre, exact_names[i]))
            return true;
    }

    return db_spoken_is_podcast_genre(genre);
}

/* The marks a genre may open with, ahead of the book's or show's own. A
 * plural before its singular, so "Audiobooks/" is not taken for
 * "Audiobook" and an 's'. */
static const char * const mark_names[] = {
    "audiobooks",
    "audiobook",
    "audio books",
    "audio book",
    "spoken word",
    "podcasts",
    "podcast",
    NULL
};

size_t db_spoken_mark_len(const char *genre)
{
    int i;

    for (i = 0; mark_names[i]; i++)
    {
        size_t len = strlen(mark_names[i]);
        const char *p = genre + len;

        if (strncasecmp(genre, mark_names[i], len))
            continue;
        while (*p == ' ')
            p++;
        if (*p != '/')
            continue;
        p++;
        while (*p == ' ')
            p++;
        return *p ? (size_t)(p - genre) : 0;
    }

    return 0;
}

/* ------------------------------------------------------------------ *
 * the seek table                                                     *
 * ------------------------------------------------------------------ */

/* A run is spoken genres of one kind lying next to each other in the genre
 * tag file, which is sorted, so each mark's genres ("Audiobook/Fantasy",
 * "Podcast/News") form one run however many a library has. Only spellings
 * that sort between music genres take a run of their own. Static rather than
 * allocated, because a core_alloc shrinks the audio buffer and rebuffers the
 * current track. */
#define SPOKEN_SEEK_MAX 64

/* Long enough for any genre worth matching; a longer one arrives truncated
 * and simply fails to match. */
#define SPOKEN_GENRE_BUFSZ 128

static long spoken_seek[SPOKEN_SEEK_MAX];     /* a run's first genre */
static long spoken_last[SPOKEN_SEEK_MAX];     /* and its last */
static bool spoken_podcast[SPOKEN_SEEK_MAX];  /* that run is a podcast's */
static int spoken_ct;
static bool spoken_read;        /* a build has finished since boot */

/* Cleared by db_spoken_build(), which runs when the commit the tables were
 * read at is no longer the current one -- a commit moves their seeks too. */
static void groups_invalidate(void);

/* The search state is static rather than automatic because this runs inside
 * tagcache_search(), on whichever thread happened to start a search: a
 * struct tagcache_search is some seven hundred bytes and putting that spike
 * on an arbitrary stack is not worth the byte count it saves. Only one build
 * runs at a time -- tagcache.c guarantees it. */
static struct tagcache_search build_tcs;
static char build_buf[TAGCACHE_BUFSZ];

bool db_spoken_build(void)
{
    long run_next = -1;     /* the seek just past the last spoken genre */

    spoken_read = false;    /* not "none" while the table is half built */
    spoken_ct = 0;
    /* The album and artist seeks below are into tag files the commit that
     * brought us here re-sorted, so they are as stale as the genre ones. */
    groups_invalidate();

    if (!tagcache_search(&build_tcs, tag_genre))
        return false;

    /* No filter and no clause, so this walks the genre tag file itself rather
     * than the master index -- one pass over the distinct genres, not over
     * every track. */
    while (tagcache_get_next(&build_tcs, build_buf, sizeof build_buf))
    {
        bool podcast;

        if (!db_spoken_is_spoken_genre(build_buf))
            continue;

        /* A run grows only by the very next entry in the file, so no genre
         * of another kind can lie inside one. */
        podcast = db_spoken_is_podcast_genre(build_buf);
        if (spoken_ct > 0 && build_tcs.result_seek == run_next
            && spoken_podcast[spoken_ct - 1] == podcast)
        {
            spoken_last[spoken_ct - 1] = build_tcs.result_seek;
        }
        else if (spoken_ct >= SPOKEN_SEEK_MAX)
        {
            logf("db_spoken: seek table full");
            break;
        }
        else
        {
            spoken_podcast[spoken_ct] = podcast;
            spoken_seek[spoken_ct] = build_tcs.result_seek;
            spoken_last[spoken_ct++] = build_tcs.result_seek;
        }
        run_next = build_tcs.position;
    }

    tagcache_search_finish(&build_tcs);
    spoken_read = !build_tcs.failed;

    logf("db_spoken: %d runs of spoken genres", spoken_ct);

    /* A partial table would class the genres past the failure as music. */
    return !build_tcs.failed;
}

bool db_spoken_is_spoken_seek(long genre_seek)
{
    return db_spoken_kind_seek(genre_seek) != 0;
}

int db_spoken_kind_seek(long genre_seek)
{
    int i;

    for (i = 0; i < spoken_ct; i++)
    {
        if (genre_seek >= spoken_seek[i] && genre_seek <= spoken_last[i])
            return spoken_podcast[i] ? 2 : 1;
    }

    return 0;
}

/* ------------------------------------------------------------------ *
 * the albums and artists that are books                              *
 * ------------------------------------------------------------------ */

/* Album, album artist and canonical artist are unique-valued, so their tag
 * files hold one entry per distinct string with no track behind it -- there
 * is nothing to ask about the genre of. Albums and album artists are answered
 * by tagcache's album tables. Canonical artist has no row there, so a table
 * answers for it instead, built once per commit by asking the database which
 * artists hold spoken word and which hold music.
 *
 * A group is a book when it holds spoken word and no music. That is the same
 * answer a tag_virt_spoken clause gives -- a filtered list keeps a group as
 * soon as one of its tracks passes -- so a mixed album reads as music whether
 * it was asked by clause or by table, and the two routes cannot disagree.
 * Buying that is the whole of what the second pass is for.
 *
 * A library with more spoken-word groups than a table holds keeps the first
 * of them; the rest read as music. */
#define SPOKEN_GROUP_MAX 192

/* ------------------------------------------------------------------ *
 * which kinds are kept apart                                         *
 * ------------------------------------------------------------------ */

bool db_spoken_is_episode(const char *genre)
{
    return db_spoken_is_podcast_genre(genre);
}

int db_spoken_kinds_held(void)
{
    int i, kinds = 0;

    if (!spoken_read)
        return -1;
    for (i = 0; i < spoken_ct; i++)
        kinds |= 1 << (spoken_podcast[i] ? 2 : 1);
    return kinds;
}

int db_spoken_apart(void)
{
    return (global_settings.segregate_audiobooks ? 1 << 1 : 0)
           | (global_settings.segregate_podcasts ? 1 << 2 : 0);
}

bool db_spoken_kind_apart(int kind)
{
    return kind > 0 && (db_spoken_apart() & (1 << kind));
}

/* The clause a list keeps music by, and its opposite, for the kinds kept
 * apart now: spoken == 0 and spoken > 0 for both, else != and == the one */
static void apart_clauses(struct tagcache_search_clause *music,
                          struct tagcache_search_clause *apart)
{
    int mask = db_spoken_apart();
    int kind = mask == 1 << 1 ? 1 : mask == 1 << 2 ? 2 : 0;

    memset(music, 0, sizeof(*music));
    music->tag = tag_virt_spoken;
    music->numeric = true;
    music->source = source_constant;
    music->type = kind ? clause_is_not : clause_is;
    music->numeric_data = kind;
    if (apart)
    {
        *apart = *music;
        apart->type = kind ? clause_is : clause_gt;
    }
}

void db_spoken_music_clause(struct tagcache_search_clause *c)
{
    apart_clauses(c, NULL);
}

static struct spoken_group {
    int tag;
    long seek[SPOKEN_GROUP_MAX];
    int ct;
    bool valid;
} spoken_groups[] = {
    { tag_virt_canonicalartist,  { 0 }, 0, false },
};

/* Set for the length of one build; see db_spoken_group_ensure(). */
static bool groups_building;

/* Set by a commit, and read by a build to find out one landed inside it. */
static bool groups_disturbed;

static void groups_invalidate(void)
{
    unsigned int i;

    /* Emptied, not just marked: a list can ask before anything rebuilds it,
     * and stale seeks match the wrong groups where an empty table hides
     * nothing. */
    for (i = 0; i < ARRAYLEN(spoken_groups); i++)
    {
        spoken_groups[i].valid = false;
        spoken_groups[i].ct = 0;
    }

    groups_disturbed = true;
}

/* Its own search state, not build_tcs. A search started here runs
 * spoken_table_update() on the way in, which may rebuild the genre table
 * through db_spoken_build() -- and that uses build_tcs, so a shared struct
 * would be clobbered by the nested search while this one is set up. */
static struct tagcache_search group_tcs;
static uint32_t group_uniqbuf[SPOKEN_GROUP_MAX];

/* Set by a build for its two passes; tagcache keeps the pointers */
static struct tagcache_search_clause is_spoken_clause;
static struct tagcache_search_clause is_music_clause;

/* The kinds the tables were built for */
static int groups_mask;

static struct spoken_group *group_for(int tag)
{
    unsigned int i;

    for (i = 0; i < ARRAYLEN(spoken_groups); i++)
    {
        if (spoken_groups[i].tag == tag)
            return &spoken_groups[i];
    }

    return NULL;
}

/* Fill the table with every group holding a spoken-word track. */
static bool collect_spoken(struct spoken_group *g)
{
    g->ct = 0;

    if (!tagcache_search(&group_tcs, g->tag))
        return false;

    /* Without this the search reports one result per track rather than one
     * per group, and a single book would fill the table on its own. */
    tagcache_search_set_uniqbuf(&group_tcs, group_uniqbuf,
                                sizeof(group_uniqbuf));
    tagcache_search_add_clause(&group_tcs,
                        (struct tagcache_search_clause *)&is_spoken_clause);

    while (tagcache_get_next(&group_tcs, build_buf, sizeof(build_buf)))
    {
        if (g->ct >= SPOKEN_GROUP_MAX)
        {
            logf("db_spoken: group table full");
            break;
        }
        g->seek[g->ct++] = group_tcs.result_seek;
    }

    tagcache_search_finish(&group_tcs);

    return true;
}

/* Take back out of it every group that holds music too, leaving the books.
 *
 * No uniqbuf, unlike the pass above. This one's results are the groups holding
 * music, which is most of the library, and a buffer big enough to unique them
 * would dwarf the table it is protecting -- so the search reports one result
 * per track and this walks the candidates for each. Marking is idempotent, so
 * a group arriving twice simply fails to match the second time, and the walk
 * stops as soon as every candidate has been struck out. */
static bool drop_mixed(struct spoken_group *g)
{
    int i, kept = 0;
    int left = g->ct;

    if (left == 0)
        return true;

    if (!tagcache_search(&group_tcs, g->tag))
        return false;

    tagcache_search_add_clause(&group_tcs,
                        (struct tagcache_search_clause *)&is_music_clause);

    while (left > 0
           && tagcache_get_next(&group_tcs, build_buf, sizeof(build_buf)))
    {
        for (i = 0; i < g->ct; i++)
        {
            if (g->seek[i] == group_tcs.result_seek)
            {
                /* A seek is an offset into the tag file, so no real entry
                 * sits at -1 and marking is free of a second array. */
                g->seek[i] = -1;
                left--;
                break;
            }
        }
    }

    tagcache_search_finish(&group_tcs);

    for (i = 0; i < g->ct; i++)
    {
        if (g->seek[i] >= 0)
            g->seek[kept++] = g->seek[i];
    }
    g->ct = kept;

    return true;
}

bool db_spoken_group_ensure(int tag)
{
    struct spoken_group *g = group_for(tag);

    if (tag == tag_genre)
        return spoken_read;
    if (tag == tag_album || tag == tag_albumartist)
        return tagcache_album_count() > 0;
    if (!g)
        return false;

    if (g->valid && groups_mask == db_spoken_apart())
        return true;
    g->valid = false;

    /* One build at a time, and the loser goes away rather than waiting.
     *
     * A pass can yield -- build_lookup_list() in tagcache.c does once per
     * entry it accepts from the disk, though not while it walks the RAM copy
     * -- so another thread can arrive while one is building.
     * A second entrant would memset group_tcs out from under the first, so it
     * is turned away instead, with the table left invalid for it to try again
     * on its next visit. Blocking would put a browse behind a background pass,
     * which is the worse of the two; the same trade tagcache.c makes for the
     * genre table.
     *
     * The flag is enough on its own: nothing between the test and the set
     * yields, so no other thread can run in between. */
    if (groups_building)
        return false;

    groups_building = true;
    groups_mask = db_spoken_apart();
    apart_clauses(&is_music_clause, &is_spoken_clause);

    /* A pass that could not read the database empties the table rather than
     * leaving a half-built one standing: nothing is then hidden, and the
     * table stays invalid so the next caller builds it again.
     *
     * A commit landing between the two passes costs the build the same way:
     * the seeks the first gathered are into a tag file the commit re-sorted,
     * and the second reads the new one. That gap is the only place a commit
     * can land -- a search holds tagcache's write lock and a commit waits for
     * it -- and groups_invalidate() is how it announces itself. */
    if (collect_spoken(g))
    {
        groups_disturbed = false;

        if (drop_mixed(g) && !groups_disturbed)
            g->valid = true;
    }

    if (!g->valid)
        g->ct = 0;

    groups_building = false;

    logf("db_spoken: %d books by tag %d", g->ct, g->tag);

    return g->valid;
}

bool db_spoken_group_tag(int tag)
{
    /* Their tables come and go with the RAM copy. A tag without one leaves
     * the browse unfiltered, rather than listing books as music and then
     * filtering their tracks away a level down. A genre is answered by the
     * seek table itself. */
    if (tag == tag_album || tag == tag_albumartist)
        return tagcache_is_in_ram();
    return tag == tag_genre || group_for(tag) != NULL;
}

/* Every album of that name is kept apart, whoever it is by */
static bool album_is_book(long seek)
{
    struct tagcache_album al;
    int n = tagcache_album_find_name(seek);
    bool book = n >= 0;

    while (book && tagcache_album_get(n++, &al) && al.album_seek == seek)
        book = db_spoken_album_is_kind(&al, 0);
    return book;
}

/* Of an artist's albums, how many are of a kind kept apart */
static int artist_apart_albums(const struct tagcache_artist *ar)
{
    return (db_spoken_kind_apart(1) ? ar->spoken_albums - ar->podcast_albums
                                    : 0)
           + (db_spoken_kind_apart(2) ? ar->podcast_albums : 0);
}

int db_spoken_album_kind(const struct tagcache_album *al)
{
    if (al->spoken != al->tracks)
        return 0;
    return al->podcast == al->tracks ? 2 : 1;
}

bool db_spoken_album_is_kind(const struct tagcache_album *al, int kind)
{
    int k = db_spoken_album_kind(al);

    return kind ? k == kind : db_spoken_kind_apart(k);
}

bool db_spoken_artist_has_book(long seek, int kind)
{
    struct tagcache_artist ar;

    if (!tagcache_artist_get(tagcache_artist_find(seek), &ar))
        return false;
    if (kind == 2)
        return ar.podcast_albums > 0;
    if (kind == 1)
        return ar.spoken_albums > ar.podcast_albums;
    return artist_apart_albums(&ar) > 0;
}

bool db_spoken_album_is_podcast(long album_seek, long artist_seek)
{
    struct tagcache_album al;
    struct tagcache_search tcs;
    char genre[SPOKEN_GENRE_BUFSZ];
    bool podcast;

    if (!tagcache_album_get(tagcache_album_find(album_seek, artist_seek), &al)
        || !tagcache_search(&tcs, tag_genre))
        return false;
    podcast = tagcache_retrieve(&tcs, al.first, tag_genre, genre, sizeof(genre))
              && db_spoken_is_podcast_genre(genre);
    tagcache_search_finish(&tcs);
    return podcast;
}

bool db_spoken_album_has_book(long seek, int kind)
{
    struct tagcache_album al;
    int n = tagcache_album_find_name(seek);

    while (n >= 0 && tagcache_album_get(n++, &al) && al.album_seek == seek)
        if (db_spoken_album_is_kind(&al, kind))
            return true;
    return false;
}

bool db_spoken_group_is_book(int tag, long seek)
{
    const struct spoken_group *g = group_for(tag);
    struct tagcache_artist ar;
    int i;

    if (tag == tag_genre)
        return db_spoken_kind_apart(db_spoken_kind_seek(seek));
    if (tag == tag_album)
        return album_is_book(seek);
    if (tag == tag_albumartist)
        return tagcache_artist_get(tagcache_artist_find(seek), &ar)
               && artist_apart_albums(&ar) == ar.albums;
    if (!g)
        return false;

    for (i = 0; i < g->ct; i++)
    {
        if (g->seek[i] == seek)
            return true;
    }

    return false;
}

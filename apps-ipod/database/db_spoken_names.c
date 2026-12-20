/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The genre names that mean spoken word, and matching one. Plain string work
 * with nothing of the database in it, so soundscan links it as the player
 * does: what one leaves unmeasured, the other does too.
 ****************************************************************************/

#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include "config.h"
#include "string-extra.h"
#include "database/db_spoken.h"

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

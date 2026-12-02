/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * A file's media type folded into its genre, so a book tagged by media type
 * is a book everywhere the genre is read -- the database, and the playing
 * track -- with its own genre kept beside the mark. Only a media type naming
 * an audiobook or a podcast counts: the same tags commonly hold the source
 * medium instead, "CD" or "Digital Media", which says nothing here.
 ****************************************************************************/

#include <stdbool.h>
#include <stdio.h>
#include "platform.h"
#include "strcasecmp.h"
#include "string-extra.h"
#include "metadata.h"
#include "media_kind.h"

static void set(struct mp3entry *id3, unsigned char kind)
{
    if (id3->media_kind == 0)
        id3->media_kind = kind;
}

void media_kind_text(const char *value, struct mp3entry *id3)
{
    if (strcasestr(value, "audiobook") || strcasestr(value, "audio book"))
        set(id3, MEDIA_KIND_BOOK);
    else if (strcasestr(value, "podcast"))
        set(id3, MEDIA_KIND_PODCAST);
}

void media_kind_stik(unsigned long n, struct mp3entry *id3)
{
    if (n == 2)
        set(id3, MEDIA_KIND_BOOK);
    else if (n == 21)
        set(id3, MEDIA_KIND_PODCAST);
}

bool media_kind_user_tag(const char *key, const char *value,
                         struct mp3entry *id3)
{
    if (strcasecmp(key, "mediatype") && strcasecmp(key, "media type")
        && strcasecmp(key, "itunesmediatype"))
        return false;
    media_kind_text(value, id3);
    return true;
}

void media_kind_fold(struct mp3entry *id3)
{
    const char *genre = id3->genre_string;
    const char *mark;

    if (id3->media_kind == MEDIA_KIND_BOOK)
    {
        mark = "Audiobook";
        if (genre && (strcasestr(genre, "audiobook")
                      || strcasestr(genre, "audio book")))
            return;
    }
    else if (id3->media_kind == MEDIA_KIND_PODCAST)
    {
        mark = "Podcast";
        if (genre && !strncasecmp(genre, "podcast", 7))
            return;
    }
    else
        return;

    if (genre && *genre)
    {
        size_t keep = sizeof(id3->media_genre) - strlen(mark) - 2;

        snprintf(id3->media_genre, sizeof(id3->media_genre), "%s/%s",
                 mark, genre);
        /* A cut genre ends at a character, not inside one */
        if (strlen(genre) > keep)
        {
            while (keep > 0 && ((unsigned char)genre[keep] & 0xc0) == 0x80)
                keep--;
            id3->media_genre[strlen(mark) + 1 + keep] = '\0';
        }
    }
    else
        strlcpy(id3->media_genre, mark, sizeof(id3->media_genre));
    id3->genre_string = id3->media_genre;
}

/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * A file's media type, where it names an audiobook or a podcast, read into
 * struct mp3entry's media_kind: from a MEDIATYPE, MEDIA TYPE or
 * ITUNESMEDIATYPE user tag in any format, ID3's TMED frame or MP4's stik
 * atom. media_kind_fold() then writes it into the genre, which is what the
 * player reads spoken word from.
 ****************************************************************************/
#ifndef _MEDIA_KIND_H
#define _MEDIA_KIND_H

#include <stdbool.h>

struct mp3entry;

/* media_kind's values; 0 is any other media type, or none */
#define MEDIA_KIND_BOOK    1
#define MEDIA_KIND_PODCAST 2

/* Takes a media type user tag, any case, and says whether it was one */
bool media_kind_user_tag(const char *key, const char *value,
                         struct mp3entry *id3);

/* From text such as "Audiobook" or "Podcast" */
void media_kind_text(const char *value, struct mp3entry *id3);

/* From MP4's stik number: 2 an audiobook, 21 a podcast */
void media_kind_stik(unsigned long n, struct mp3entry *id3);

/* Puts the media type ahead of the genre, "Audiobook/Fantasy", or makes it
 * the genre where there is none. A genre that already says as much is left
 * alone. Once per file, after its tags are read. */
void media_kind_fold(struct mp3entry *id3);

#endif /* _MEDIA_KIND_H */

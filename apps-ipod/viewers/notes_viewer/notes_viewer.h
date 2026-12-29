/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to notes_viewer.c: the liner notes screen, a page at a time --
 * an album's, a person's, or any other -- and the links between them.
 ****************************************************************************/

#ifndef _NOTES_VIEWER_H_
#define _NOTES_VIEWER_H_

/* liner_notes_colours: where a page's colours come from */
enum
{
    NOTES_COLOURS_ART = 0,      /* its own picture, held to a deep or pale
                                   tint; a page without one keeps the last */
    NOTES_COLOURS_THEME,        /* the theme's, through dynamic colours */
    NOTES_COLOURS_TEXT_VIEWER,  /* the text viewer's colour mode */
    NOTES_COLOURS_CUSTOM,       /* text, links and page each chosen */
};

/* Under Custom, where the text, the links or the page take their colour */
enum
{
    NOTES_FROM_ART = 0,         /* the page's picture: its vivid colour for
                                   text and links, a deep or pale tint of
                                   its main one for the page */
    NOTES_FROM_THEME,
    NOTES_FROM_WHITE,
    NOTES_FROM_BLACK,
    NOTES_FROM_CHOSEN,          /* one set with the colour picker */
};

/* Custom's dim text, headings and pull lines: NOTES_STYLE_AUTO, as the text
 * and links make them, or a NOTES_FROM_* one more than its own value */
#define NOTES_STYLE_AUTO 0

/* liner_notes_subheadings: how a `##` heading or deeper is set */
enum
{
    NOTES_SUB_UNDERLINED = 0,
    NOTES_SUB_BOLD,             /* bold at the body's size, no rule */
};

/* liner_notes_open_at: where Liner Notes from Now Playing opens */
enum
{
    NOTES_OPEN_TRACK = 0,       /* the playing track's section or row */
    NOTES_OPEN_ALBUM,           /* the top of the album's page */
};

/* liner_notes_when_playing: where playing from a page goes */
enum
{
    NOTES_PLAYING_WPS = 0,      /* to Now Playing */
    NOTES_PLAYING_STAY,         /* back to the page, where it was */
};

/* liner_notes_lyrics: what a lyrics link opens */
enum
{
    NOTES_LYRICS_VIEWER = 0,    /* the lyrics screen for the playing track,
                                   else a page */
    NOTES_LYRICS_PAGE,          /* always a page */
};

/* The option callbacks of Custom's rows: choosing Chosen Colour opens the
 * colour picker on that row's colour */
void notes_chose_text(int value);
void notes_chose_links(int value);
void notes_chose_page(int value);
void notes_chose_dim(int value);
void notes_chose_heads(int value);
void notes_chose_quote(int value);

/* The page of the playing track's album, at the track. Each of these
 * returns a GO_TO_* code: GO_TO_DBBROWSER when the library browser is armed
 * with an album or an artist to go to, GO_TO_WPS when something was set
 * playing. */
int notes_viewer(void);

/* The page of the album `a`, whether or not it is playing */
struct notes_album;
int notes_album(const struct notes_album *a);

/* The page of the person called `name`: their written page, else one made
 * from the library and the pages that name them. notes_bio() is the same,
 * for the Biography rows. */
int notes_person(const char *name);
int notes_bio(const char *name);

#endif /* _NOTES_VIEWER_H_ */

/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Artist Portraits: the coverflow carousel (screens/covers/carousel.c) over
 * the album-artist list, showing artist photos from <artist>/folder.jpg. A
 * second carousel_model beside album_covers.c, whose data is the album-artist
 * index; selecting an artist opens that album-artist's own album listing.
 * Under Split Album Artists the list is split as Music > Album Artist is.
 ****************************************************************************/

#include <string.h>
#include "string-extra.h"    /* strmemccpy */
#include "config.h"
#include "system.h"          /* ALIGN_BUFFER */
#include "settings/settings.h"        /* global_settings */
#include "database/tagcache.h"   /* UNTAGGED */
#include "system/collate.h"
#include "metadata.h"        /* struct mp3entry */
#include "audio.h"           /* audio_status, audio_current_track */
#include "draw/screen_access.h"   /* screens[], SCREEN_MAIN */
#include "lcd.h"
#include "font.h"
#include "screens/browse/browser_db.h"         /* browser_db_enter_artist_albums_on_next_load */
#include "root_menu.h"       /* GO_TO_* screen codes, MENU_ATTACHED_USB */
#include "album_covers.h"    /* artist_portraits(), ALBUM_NAME_* */
#include "carousel.h"
#include "draw/line.h"              /* TEXT_FIT_BUF */
#include "lang.h"
#include "speech/talk.h"
#include "database/db_summary.h" /* build_artist_index() */
#include "database/db_featured.h"   /* db_names_split() */
#include "database/db_names.h"

/* "Resume to this slide on next open", set by artist_enter() and consumed by
 * artist_set_initial(). Trap: the album model's pf_resume_* pair cannot be
 * shared. The indices address different arrays, nothing records which model
 * wrote one, and either model's set_initial() consumes whatever is pending, so
 * an album index left by Album Covers would open this screen on an unrelated
 * artist. */
static int  artist_resume_index;
static bool artist_resume_valid = false;

static char *entry_name(const struct artist_data *d, char *buf, size_t size)
{
    return db_summary_name(&carousel_idx, tag_albumartist, d->seek, buf, size);
}

static char *artist_name(int index, char *buf, size_t size)
{
    return entry_name(&carousel_idx.artist_index[index], buf, size);
}

/* The slide for the album-artist of `id3`, or -1 if this list has no such
 * artist. Matched by name rather than by any position carried in the database:
 * artist_build_index() re-sorts the list when "Sort Artists By" is set to
 * plays, so index order is not stable between opens. */
static int artist_find_index(const struct mp3entry *id3)
{
    const char *current = UNTAGGED;
    char name[TAGCACHE_BUFSZ];
    struct db_featured_names parts;
    int len;

    if (!id3)
        return -1;

    /* This list is built from the album-artist tag, so prefer that; a file
     * carrying only a track artist is filed under that instead. */
    if (id3->albumartist)
        current = id3->albumartist;
    else if (id3->artist)
        current = id3->artist;
    len = strlen(current);

    /* A split album artist's album is the first artist's */
    if (db_names_active() && db_names_split(current, &parts) > 0)
    {
        current = parts.name[0];
        len = parts.len[0];
    }

    for (int i = 0; i < carousel_idx.artist_ct; i++)
    {
        artist_name(i, name, sizeof(name));
        if (db_featured_name_eq(name, strlen(name), current, len))
            return i;
    }

    return -1;
}

/* By name, past a leading article under Sort Ignoring The/A/An */
static int compare_artists_by_name(const void *a_v, const void *b_v)
{
    char an[TAGCACHE_BUFSZ], bn[TAGCACHE_BUFSZ];

    return collate_cmp(carousel_sort_name(entry_name(a_v, an, sizeof(an))),
                       carousel_sort_name(entry_name(b_v, bn, sizeof(bn))));
}

/* Most played first, ties by name, so a library where nothing has been
 * played looks as it does sorted by name */
static int compare_artists_by_plays(const void *a_v, const void *b_v)
{
    const struct artist_data *a = a_v;
    const struct artist_data *b = b_v;

    if (a->playcount != b->playcount)
        return b->playcount - a->playcount;
    return compare_artists_by_name(a_v, b_v);
}

/* carousel_model.build_index: the album-artist list into the shared buffer,
 * built again on every open. The database's own order is by name, so it
 * needs sorting only for plays or articles, or when split artists with no
 * string of their own have been added after it. */
static int artist_build_index(void)
{
    void *buf = carousel_idx.buf;
    size_t buf_size = carousel_idx.buf_sz;
    bool by_plays = carousel_artist_order() == SORT_ARTISTS_BY_PLAYS;
    bool added = db_names_ensure();
    int res;

    ALIGN_BUFFER(buf, buf_size, sizeof(long));

    res = db_summary_load_artists(&carousel_idx, &buf, &buf_size);
    if (res < SUCCESS)
        return res;

    carousel_idx.buf = buf;
    carousel_idx.buf_sz = buf_size;
    carousel_idx.album_ct = 0;   /* artist model has no album list */

    if (by_plays)
        qsort(carousel_idx.artist_index, carousel_idx.artist_ct,
              sizeof(struct artist_data), compare_artists_by_plays);
    else if (added || carousel_skips_articles())
        qsort(carousel_idx.artist_index, carousel_idx.artist_ct,
              sizeof(struct artist_data), compare_artists_by_name);

    return SUCCESS;
}

static int artist_count(void)
{
    return carousel_idx.artist_ct;
}

/* carousel_model.art_key for the artist model: the shared cache's key for this
 * album-artist's own folder, resolved when the index was built. */
static unsigned int artist_art_key(int index)
{
    return carousel_idx.artist_index[index].art_hash;
}

/* carousel_model.fallback_key: with no portrait, the latest album's cover */
static unsigned int artist_fallback_key(int index)
{
    return global_settings.db_artist_cover
           ? carousel_idx.artist_index[index].cover_hash : 0;
}

/* Select an artist: open that album-artist's own album listing in the database
 * browser (armed for the next load; BACK returns here). Records the slide to
 * resume to, so backing out lands on the artist just visited rather than on
 * the first one. */
static int artist_enter(int index)
{
    char name[TAGCACHE_BUFSZ];

    artist_resume_index = index;
    artist_resume_valid = true;
    browser_db_enter_artist_albums_on_next_load(
                                carousel_idx.artist_index[index].seek,
                                artist_name(index, name, sizeof(name)));
    return GO_TO_ALBUM_COVERS_TRACKS;
}

/* The first letter of the name an artist sorts by, which is what the letter
 * jumps compare. */
static int artist_initial(int index)
{
    char name[TAGCACHE_BUFSZ];

    return collate_initial(carousel_sort_name(artist_name(index, name,
                                                          sizeof(name))));
}

/* Jump to the next/previous artist whose name starts with a different letter. */
static int artist_jump_next(void)
{
    int current = artist_initial(center_index);
    for (int i = center_index + 1; i < carousel_idx.artist_ct; i++)
        if (artist_initial(i) != current)
            return i;
    return carousel_idx.artist_ct - 1;
}

/* Step back to the first artist of a letter run. Same walk as the album
 * model's jmp_idx_prev() -- see its comment for why the two cases collapse
 * into one walk, and for where the shape came from. */
static int artist_jump_prev(void)
{
    int i = center_index - 1;
    int current;

    if (i <= 0)
        return 0;

    current = artist_initial(i);
    while (i > 0 && artist_initial(i - 1) == current)
        i--;
    return i;
}

/* The artist name caption -- a single line, positioned like the album name line
 * (album covers' second, artist/year line has no artist-mode equivalent). */
static void artist_draw_text(void)
{
    struct pf_caption cap;
    int txt_x, txt_y;
    char name[TAGCACHE_BUFSZ], fit[TEXT_FIT_BUF];
    const char *line;

    if (global_settings.album_covers_show_album_name == ALBUM_NAME_HIDE)
        return;

    artist_name(center_index, name, sizeof(name));
    struct viewport *saved_vp = carousel_text_begin();
    lcd_set_foreground(pf_fg_color);
    lcd_setfont(pf_bold_font);
    line = carousel_caption_fit(name, fit, sizeof(fit));
    /* Nothing but the slide decides this caption, hence the 0 variant. */
    if (carousel_caption_changed(center_index, 0))
        set_scroll_line(line, PF_SCROLL_ALBUM);

    /* One line where the album carousel draws two. The engine reserves the
     * same band either way and centres whatever it is given in it, so this
     * lands in the middle of that band rather than sitting high in space
     * sized for a pair -- which is what made it read as misaligned against
     * the same screen showing albums. */
    carousel_caption_layout(false, &cap);
    txt_y = cap.y1;

    txt_x = get_scroll_line_offset(PF_SCROLL_ALBUM);
    lcd_putsxy(txt_x, txt_y, line);
    lcd_setfont(screens[SCREEN_MAIN].getuifont());
    carousel_text_end(saved_vp);
}

static void carousel_sort_noop(void)
{
}

static void artist_set_initial(const char *selected_file);

/* carousel_model.on_menu: the same Carousel settings menu the album carousel
 * opens. Artists have no pfraw cache, so the album model's cache_version
 * follow-up has no artist equivalent. */
static int artist_on_menu(void)
{
    int old_show_name = global_settings.album_covers_show_album_name;
    bool old_statusbar = global_settings.album_covers_statusbar;
    int old_reflection = global_settings.album_covers_reflection;
    int old_sort = carousel_artist_order();
    bool old_articles = carousel_skips_articles();
    int old_filter[CAROUSEL_FILTER_SLOTS];
    char old_chain[CAROUSEL_FILTER_MAX];
    long seek = carousel_idx.artist_index[center_index].seek;
    int32_t commitid = carousel_idx.commitid;
    uint32_t generation = carousel_idx.generation;

    memcpy(old_filter, global_settings.album_covers_filter, sizeof(old_filter));
    strmemccpy(old_chain, global_settings.album_covers_filter_chain,
               sizeof(old_chain));

    if (carousel_settings_menu() == MENU_ATTACHED_USB)
        return GO_TO_ROOT;

    /* The caption layout and the reflection decide the text margin and the
     * status bar decides the viewport, all computed during init(), and init()
     * sorts the index -- so a change to any of them needs a full rebuild, not
     * just a redraw. The artist on screen stays on screen. */
    if (global_settings.album_covers_show_album_name != old_show_name
        || global_settings.album_covers_statusbar != old_statusbar
        || global_settings.album_covers_reflection != old_reflection
        || carousel_artist_order() != old_sort
        || carousel_skips_articles() != old_articles)
    {
        if (!carousel_reinit())
            return GO_TO_PREVIOUS;
        /* The seek names the same artist only within one commit, and one
         * no longer shown leaves the carousel where it opens */
        int i = carousel_idx.artist_ct;

        if (carousel_idx.commitid == commitid
            && carousel_idx.generation == generation)
            for (i = 0; i < carousel_idx.artist_ct; i++)
                if (carousel_idx.artist_index[i].seek == seek)
                    break;
        if (i < carousel_idx.artist_ct)
            set_current_slide(i);
        else
            artist_set_initial(NULL);
    }

    /* A treatment reaches a slide only as it is loaded, so the decoded ones
     * have to go */
    if (memcmp(old_filter, global_settings.album_covers_filter,
               sizeof(old_filter))
        || strcmp(old_chain, global_settings.album_covers_filter_chain))
        carousel_drop_slides();

    /* Re-apply the live geometry settings (zoom / margins / tilt). */
    carousel_refresh();
    return CAROUSEL_MENU_RELOADED;
}

/* Where to open: the artist just visited, else whoever is playing, else the
 * top of the list. The same order the album model uses, minus its
 * selected_file case -- nothing enters this screen with a file in hand. */
static void artist_set_initial(const char *selected_file)
{
    int index;

    (void)selected_file;

    if (artist_resume_valid)
    {
        artist_resume_valid = false;
        set_current_slide(artist_resume_index);
        return;
    }

    index = audio_status() ? artist_find_index(audio_current_track()) : -1;
    set_current_slide(index >= 0 ? index : 0);
}

/* carousel_model.on_context: the artist's every album, played or queued as
 * one, through the album carousel's cover menu */
static int artist_on_context(int index)
{
    char name[TAGCACHE_BUFSZ];
    struct album_data artist = {
        .seek = -1,
        .artist_seek = carousel_idx.artist_index[index].seek,
    };

    artist_resume_index = index;
    artist_resume_valid = true;
    carousel_cover_arm(&artist, artist_name(index, name, sizeof(name)));
    return CAROUSEL_CONTEXT;
}

static void artist_speak(int index)
{
    static char name[TAGCACHE_BUFSZ];   /* UI thread only, off its stack */
    talk_name(artist_name(index, name, sizeof(name)), false);
}

static const struct carousel_model artist_model = {
    .build_index = artist_build_index,
    .count       = artist_count,
    .art_key     = artist_art_key,
    .fallback_key = artist_fallback_key,
    .enter       = artist_enter,
    .jump_prev   = artist_jump_prev,
    .jump_next   = artist_jump_next,
    .draw_text   = artist_draw_text,
    .sort_next   = carousel_sort_noop,
    .sort_prev   = carousel_sort_noop,
    .set_initial = artist_set_initial,
    .on_menu     = artist_on_menu,
    .on_context  = artist_on_context,
    .speak       = artist_speak,
    .owns_cache_version = false,
    .title       = (const char *)ID2P(LANG_ARTIST_PORTRAITS),
};

int artist_portraits(const char *selected_file)
{
    int ret;

    while ((ret = carousel_run(&artist_model, selected_file))
           == CAROUSEL_CONTEXT)
    {
        ret = carousel_cover_menu();
        if (ret != GO_TO_PREVIOUS)
        {
            /* Back from Go to Artist's albums comes back to this artist */
            if (ret != GO_TO_ALBUM_COVERS_TRACKS)
                artist_resume_valid = false;
            break;
        }
    }
    return ret;
}

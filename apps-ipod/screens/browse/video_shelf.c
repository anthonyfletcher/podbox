/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The Videos screen: Search, over the shows and the videos' titles;
 * Continue Watching, the videos part watched, the last watched first;
 * Movies by title; TV Shows, each show's seasons and each
 * season's episodes in their order; Music Videos by artist; and Video
 * Podcasts, each show's episodes. A row with nothing in it is not shown,
 * nor is a show's season list when it has only the one season. The top
 * rows can be moved or hidden, here by holding Select or in Edit Menus.
 *
 * Two sources: the video index (files/video_index.c) says what each video
 * is; the video marks (files/video_marks.c) which were part watched or
 * watched. Choosing a video plays it, at its resume point.
 *
 * Parts, in order:
 *   - the arena and what it holds
 *   - collecting
 *   - the lists
 *   - search
 *   - the way in
 ****************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "string-extra.h"
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "file.h"
#include "lang.h"
#include "system/collate.h"
#include "widgets/list.h"
#include "widgets/search_dialog.h"
#include "widgets/splash.h"
#include "settings/settings.h"
#include "screens/system/db_search.h"  /* the search limits */
#include "system/text_match.h"
#include "system/activity.h"
#include "system/app_buffer.h"
#include "database/path_key.h"
#include "files/video_index.h"
#include "files/video_marks.h"
#include "metadata/art_cache.h"
#include "bitmaps/podbox_icon_album.h"
#include "bitmaps/podbox_icon_track.h"
#include "root_menu.h"
#include "settings/menu_layout.h"
#include "screens/browse/browser.h"      /* browser_art_row */
#include "files/videos.h"
#ifdef HAVE_VIDEO_PLAYER
#include "viewers/video_viewer/video_viewer.h"
#endif
#include "video_shelf.h"

/* ------------------------------------------------------------------ *
 * the arena                                                          *
 * ------------------------------------------------------------------ */

#define VIDEOS_MAX 1024

struct vid
{
    uint32_t path, title, show, artist;     /* into the names */
    uint32_t seq;                           /* the mark's: higher, later */
    uint16_t permille;                      /* how far through, if started */
    uint16_t season, episode;
    uint8_t  kind;                          /* enum video_kind */
    uint8_t  state;                         /* enum video_mark_state */
};

/* The app buffer, claimed while the screen is up: the videos, the rows,
 * the marks while they are read, and the strings above them */
static struct vid *vids;
static int *rows;
static struct video_mark *marks;
static char *names;
static size_t names_sz, names_used;
static int vid_ct, row_ct, mark_ct;

/* What the list shows. A list of shows or seasons has a row for each, the
 * row's number the first video of it. */
enum view
{
    V_TOP,
    V_CONTINUE,
    V_MOVIES,
    V_SHOWS,
    V_SEASONS,              /* show_shown's */
    V_EPISODES,             /* show_shown's season_shown, or all if one */
    V_MUSIC,
    V_PODCASTS,
    V_PODCAST_EPS,          /* show_shown's */
    V_SEARCH,               /* the search box, not a list */
};

static enum view showing;
static char show_shown[VIDEO_CLASS_SHOW];
static int season_shown;

/* The top level's rows, in order, and which have anything in them */
static const struct
{
    enum view view;
    int lang_id;
} top_row[] = {
    { V_SEARCH,   LANG_DB_SEARCH },
    { V_CONTINUE, LANG_VIDEOS_CONTINUE },
    { V_MOVIES,   LANG_VIDEOS_MOVIES },
    { V_SHOWS,    LANG_VIDEOS_TV_SHOWS },
    { V_MUSIC,    LANG_VIDEOS_MUSIC },
    { V_PODCASTS, LANG_VIDEOS_PODCASTS },
};
#define TOP_ROWS ((int)ARRAYLEN(top_row))

/* The same rows as a layout (settings/menu_layout.c): which are shown, and
 * in what order. Search, Movies and TV Shows are the ways in that always
 * stay. */
static const struct layout_row videos_rows[] = {
    { LAYOUT_KEY("search"),   LANG_DB_SEARCH,       LAYOUT_KEEP },
    { LAYOUT_KEY("continue"), LANG_VIDEOS_CONTINUE, 0 },
    { LAYOUT_KEY("movies"),   LANG_VIDEOS_MOVIES,   LAYOUT_KEEP },
    { LAYOUT_KEY("tvshows"),  LANG_VIDEOS_TV_SHOWS, LAYOUT_KEEP },
    { LAYOUT_KEY("music"),    LANG_VIDEOS_MUSIC,    0 },
    { LAYOUT_KEY("podcasts"), LANG_VIDEOS_PODCASTS, 0 },
};
_Static_assert(ARRAYLEN(videos_rows) == TOP_ROWS,
               "a layout row for each top row, in the same order");

static const struct menu_layout videos_layout = {
    videos_rows, ARRAYLEN(videos_rows), true, &global_settings.videos_layout,
    NULL, 0,
};

LAYOUT_CFG_HANDLERS(videos_layout, videos_layout)

int video_shelf_layout_editor(void)
{
    return layout_editor(&videos_layout, str(LANG_VIDEOS), NULL, NULL);
}

static bool claim(void)
{
    size_t sz, fixed = VIDEOS_MAX * (sizeof(*vids) + sizeof(*rows)
                                     + sizeof(*marks));
    char *p = app_claim_buffer(&sz, "videos");

    if (p == NULL || sz < fixed + MAX_PATH)
    {
        if (p != NULL)
            app_release_buffer("videos");
        return false;
    }
    marks = (struct video_mark *)p;     p += VIDEOS_MAX * sizeof(*marks);
    vids = (struct vid *)p;             p += VIDEOS_MAX * sizeof(*vids);
    rows = (int *)p;                    p += VIDEOS_MAX * sizeof(*rows);
    names = p;
    names_sz = sz - fixed;
    return true;
}

static void release(void)
{
    app_release_buffer("videos");
}

static bool add_name(const char *s, uint32_t *at)
{
    size_t len = strlen(s) + 1;

    if (names_used + len > names_sz)
        return false;
    memcpy(names + names_used, s, len);
    *at = names_used;
    names_used += len;
    return true;
}

/* ------------------------------------------------------------------ *
 * collecting                                                         *
 * ------------------------------------------------------------------ */

static bool collect(const struct video_entry *e, void *data)
{
    struct vid *v = &vids[vid_ct];
    const struct video_mark *m;
    (void)data;

    if (vid_ct >= VIDEOS_MAX)
        return false;
    if (!add_name(e->path, &v->path) || !add_name(e->title, &v->title)
        || !add_name(e->show, &v->show) || !add_name(e->artist, &v->artist))
        return false;
    v->kind = e->kind;
    v->season = e->season;
    v->episode = e->episode;
    m = video_marks_find(marks, mark_ct, path_key(e->path));
    v->state = m ? m->state : VIDEO_MARK_NEW;
    v->permille = m ? m->permille : 0;
    v->seq = m ? m->seq : 0;
    vid_ct++;
    return true;
}

static int compare_title(const void *a, const void *b)
{
    const struct vid *x = &vids[*(const int *)a], *y = &vids[*(const int *)b];

    return collate_natcmp(names + x->title, names + y->title);
}

static int compare_recent(const void *a, const void *b)
{
    const struct vid *x = &vids[*(const int *)a], *y = &vids[*(const int *)b];

    return x->seq < y->seq ? 1 : x->seq > y->seq ? -1 : 0;
}

static int compare_show(const void *a, const void *b)
{
    const struct vid *x = &vids[*(const int *)a], *y = &vids[*(const int *)b];

    return collate_natcmp(names + x->show, names + y->show);
}

/* A show's videos in their order: season, episode, then title */
static int compare_episode(const void *a, const void *b)
{
    const struct vid *x = &vids[*(const int *)a], *y = &vids[*(const int *)b];

    if (x->season != y->season)
        return x->season - y->season;
    if (x->episode != y->episode)
        return x->episode - y->episode;
    return compare_title(a, b);
}

static int compare_artist(const void *a, const void *b)
{
    const struct vid *x = &vids[*(const int *)a], *y = &vids[*(const int *)b];
    int c = collate_natcmp(names + x->artist, names + y->artist);

    return c ? c : compare_title(a, b);
}

static bool in_view(const struct vid *v, enum view view)
{
    switch (view)
    {
        case V_SEARCH:
            return true;
        case V_CONTINUE:
            return v->state == VIDEO_MARK_STARTED;
        case V_MOVIES:
            return v->kind == VIDEO_KIND_MOVIE;
        case V_SHOWS:
            return v->kind == VIDEO_KIND_TV;
        case V_SEASONS:
            return v->kind == VIDEO_KIND_TV
                   && !strcmp(names + v->show, show_shown);
        case V_EPISODES:
            return v->kind == VIDEO_KIND_TV
                   && !strcmp(names + v->show, show_shown)
                   && (!season_shown || v->season == season_shown);
        case V_MUSIC:
            return v->kind == VIDEO_KIND_MUSIC;
        case V_PODCASTS:
            return v->kind == VIDEO_KIND_PODCAST;
        case V_PODCAST_EPS:
            return v->kind == VIDEO_KIND_PODCAST
                   && !strcmp(names + v->show, show_shown);
        default:
            return false;
    }
}

/* A list of shows or seasons: one row for each, its first video */
static bool groups(void)
{
    return showing == V_SHOWS || showing == V_PODCASTS
           || showing == V_SEASONS;
}

static bool same_group(int a, int b)
{
    if (showing == V_SEASONS)
        return vids[a].season == vids[b].season;
    return !strcmp(names + vids[a].show, names + vids[b].show);
}

/* The top level's rows, in the layout's order, that are shown and have
 * anything in them */
static int top_views[TOP_ROWS];
static int top_ct;
static bool top_have[TOP_ROWS];

static void build_top(void)
{
    top_ct = 0;
    for (int pos = 0; pos < videos_layout.count; pos++)
    {
        int k = layout_row_at(&videos_layout, pos);

        if (top_have[k] && !layout_hidden(&videos_layout, k))
            top_views[top_ct++] = k;
    }
}

static void load(void)
{
    names_used = 0;
    vid_ct = row_ct = top_ct = 0;
    mark_ct = video_marks_read(marks, VIDEOS_MAX);
    {
        static struct video_index_text text;
        video_index_each(collect, NULL, &text);
    }

    if (showing == V_TOP)
    {
        for (int t = 0; t < TOP_ROWS; t++)
        {
            top_have[t] = false;
            for (int i = 0; i < vid_ct && !top_have[t]; i++)
                top_have[t] = in_view(&vids[i], top_row[t].view);
        }
        build_top();
        return;
    }
    for (int i = 0; i < vid_ct; i++)
        if (in_view(&vids[i], showing))
            rows[row_ct++] = i;
    switch (showing)
    {
        case V_CONTINUE:
            qsort(rows, row_ct, sizeof(*rows), compare_recent);
            break;
        case V_SHOWS:
        case V_PODCASTS:
            qsort(rows, row_ct, sizeof(*rows), compare_show);
            break;
        case V_SEASONS:
        case V_EPISODES:
            qsort(rows, row_ct, sizeof(*rows), compare_episode);
            break;
        case V_MUSIC:
            qsort(rows, row_ct, sizeof(*rows), compare_artist);
            break;
        default:
            qsort(rows, row_ct, sizeof(*rows), compare_title);
            break;
    }
    if (groups())
    {
        int n = 0;

        for (int i = 0; i < row_ct; i++)
            if (!n || !same_group(rows[n - 1], rows[i]))
                rows[n++] = rows[i];
        row_ct = n;
    }
}

/* ------------------------------------------------------------------ *
 * the lists                                                          *
 * ------------------------------------------------------------------ */

static int vid_at(int n)
{
    return showing != V_TOP && n >= 0 && n < row_ct ? rows[n] : -1;
}

static const char *get_name(int n, void *data, char *buffer, size_t len)
{
    int i = vid_at(n);
    const struct vid *v;
    (void)data;

    if (showing == V_TOP)
        return str(top_row[top_views[n]].lang_id);
    if (i < 0)
        return "";
    v = &vids[i];
    if (showing == V_SHOWS || showing == V_PODCASTS)
        return names + v->show;
    if (showing == V_SEASONS)
    {
        snprintf(buffer, len, str(LANG_VIDEOS_SEASON), v->season);
        return buffer;
    }
    if (showing == V_MUSIC && names[v->artist])
    {
        snprintf(buffer, len, "%s - %s", names + v->artist, names + v->title);
        return buffer;
    }
    if (names[v->title])
        return names + v->title;
    snprintf(buffer, len, str(LANG_VIDEOS_EPISODE), v->episode);
    return buffer;
}

static unsigned int art_hash(int n, void *data)
{
    int i = vid_at(n);
    (void)data;

    return i < 0 ? 0 : art_cache_dir_hash(names + vids[i].path);
}

static const struct bitmap *get_art(int n, void *data, struct dim *size,
                                    const struct img_filter *filter,
                                    uint32_t filter_hash)
{
    return browser_art_row(n, data, art_hash, size, filter, filter_hash);
}

/* %Lr: how far through a video, for a theme's gauge: a watched one is full,
 * one never played has none */
static int get_range(int n, void *data)
{
    int i = vid_at(n);
    (void)data;

    if (i < 0 || groups() || vids[i].state == VIDEO_MARK_NEW)
        return -1;
    return vids[i].state == VIDEO_MARK_WATCHED ? 100
           : vids[i].permille / 10;
}

/* %Lp: a season's number, or an episode's; 0 for one that has none */
static int get_number(int n, void *data)
{
    int i = vid_at(n);
    (void)data;

    if (i < 0)
        return 0;
    return showing == V_SEASONS ? vids[i].season : vids[i].episode;
}

/* Seasons and episodes are numbered as tracks are */
static enum list_row_kind get_kind(int n, void *data)
{
    (void)data;
    (void)n;
    if (showing == V_TOP)
        return LIST_ROW_COMMAND;
    if (showing == V_SEASONS || showing == V_EPISODES)
        return LIST_ROW_TRACK;
    return groups() ? LIST_ROW_CONTAINER : LIST_ROW_FILE;
}

static const char *list_title(char *buffer, size_t len)
{
    switch (showing)
    {
        case V_TOP:       return str(LANG_VIDEOS);
        case V_CONTINUE:  return str(LANG_VIDEOS_CONTINUE);
        case V_MOVIES:    return str(LANG_VIDEOS_MOVIES);
        case V_SHOWS:     return str(LANG_VIDEOS_TV_SHOWS);
        case V_MUSIC:     return str(LANG_VIDEOS_MUSIC);
        case V_PODCASTS:  return str(LANG_VIDEOS_PODCASTS);
        case V_EPISODES:
            if (season_shown)
            {
                snprintf(buffer, len, str(LANG_VIDEOS_SEASON), season_shown);
                return buffer;
            }
            return show_shown;
        default:          return show_shown;
    }
}

/* A show's seasons, or straight to its episodes when it has only one */
static enum view open_show(void)
{
    int first = -1;
    bool many = false;

    for (int i = 0; i < vid_ct; i++)
        if (vids[i].kind == VIDEO_KIND_TV
            && !strcmp(names + vids[i].show, show_shown))
        {
            if (first < 0)
                first = vids[i].season;
            if (vids[i].season != first)
                many = true;
        }
    season_shown = 0;
    return many ? V_SEASONS : V_EPISODES;
}

static int top_row_at(int pos)
{
    return pos < top_ct ? top_views[pos] : -1;
}

/* Holding Select on a top row moves or hides it, as on a menu */
static int action_cb(int action, struct gui_synclist *lists)
{
    int n;

    if (layout_carried() == &videos_layout)
        return layout_carry_action(action, lists, top_row_at, build_top);
    if (action != ACTION_STD_CONTEXT || showing != V_TOP)
        return action;
    n = gui_synclist_get_sel_pos(lists);
    switch (layout_hold(&videos_layout, top_views[n], n, lists, -1))
    {
        case LAYOUT_HOLD_HIDDEN:
            build_top();
            gui_synclist_set_nb_items(lists, top_ct);
            gui_synclist_select_item(lists, MIN(n, top_ct - 1));
            break;
        case LAYOUT_HOLD_USB:
            return ACTION_STD_MENU;
    }
    return ACTION_REDRAW;
}

/* Where show() goes next: a view, or LEFT for back out of this one */
#define LEFT (-1)

/* One list, until it is left or something is chosen: a video, its path in
 * `path`; another list, or LEFT, in *next. A GO_TO_* code, GO_TO_PREVIOUS
 * unless the list went to the root or Now Playing. */
static int show(char *path, size_t size, int *selection, int *next)
{
    struct simplelist_info info;
    static char title[VIDEO_CLASS_SHOW];
    int ret = GO_TO_PREVIOUS, count;

    path[0] = '\0';
    *next = showing;
    load();
    count = showing == V_TOP ? top_ct : row_ct;
    if (count == 0)
    {
        /* a list emptied by the video just watched goes back up quietly */
        if (showing == V_TOP)
            splash(HZ * 2, ID2P(LANG_VIDEOS_EMPTY));
        *next = LEFT;
        return GO_TO_PREVIOUS;
    }
    simplelist_info_init(&info, (char *)list_title(title, sizeof(title)),
                         count, NULL);
    info.get_name = get_name;
    info.get_kind = get_kind;
    info.get_range = get_range;
    info.get_number = get_number;
    browser_albumart_invalidate();
    /* a season's episodes are numbered, as tracks are */
    if (global_settings.db_videoart && showing != V_TOP
        && showing != V_SEASONS && showing != V_EPISODES)
        info.get_albumart = get_art;
    browser_set_showing_art(info.get_albumart != NULL);
    if (info.get_albumart)
        info.row_height = global_settings.db_art_row_height;
    info.selection = MIN(*selection, count - 1);
    /* Opening on the top level, Search is scrolled off above the cursor, as
     * the Music menu's is */
    if (showing == V_TOP && info.selection == 0 && top_ct > 1
        && top_row[top_views[0]].view == V_SEARCH)
    {
        info.selection = 1;
        info.top_item = 1;
    }
    info.action_callback = action_cb;
    info.wps_on_play = true;

    if (simplelist_show_list(&info))
        ret = GO_TO_ROOT;
    else if (info.selection == -2)
        ret = GO_TO_WPS;
    else if (info.selection >= 0)
    {
        int i = vid_at(info.selection);

        *selection = info.selection;
        if (showing == V_TOP)
            *next = top_row[top_views[info.selection]].view;
        else if (showing == V_SHOWS || showing == V_PODCASTS)
        {
            strmemccpy(show_shown, names + vids[i].show, sizeof(show_shown));
            *next = showing == V_SHOWS ? open_show() : V_PODCAST_EPS;
        }
        else if (showing == V_SEASONS)
        {
            season_shown = vids[i].season;
            *next = V_EPISODES;
        }
        else if (i >= 0)
            strmemccpy(path, names + vids[i].path, size);
    }
    else
        *next = LEFT;

    browser_albumart_invalidate();
    browser_set_showing_art(false);
    return ret;
}

/* ------------------------------------------------------------------ *
 * search                                                             *
 * ------------------------------------------------------------------ */

/* The shows whose name matches, each once, then the videos whose title or
 * artist does. A row is a video's index, with SEARCH_SHOW set for the show
 * that video is the first of. */
#define SEARCH_SHOW 0x40000000

static char search_text[SEARCH_MAX_QUERY + 1];

static bool has_show(const struct vid *v)
{
    return (v->kind == VIDEO_KIND_TV || v->kind == VIDEO_KIND_PODCAST)
           && names[v->show];
}

static int compare_search(const void *a, const void *b)
{
    int x = *(const int *)a & ~SEARCH_SHOW, y = *(const int *)b & ~SEARCH_SHOW;

    return (*(const int *)a & SEARCH_SHOW)
           ? collate_natcmp(names + vids[x].show, names + vids[y].show)
           : compare_title(&x, &y);
}

static int search_scan(const char *query, void *ctx)
{
    int shows, k;
    (void)ctx;

    row_ct = 0;
    if ((int)strlen(query) < db_search_min_letters())
        return 0;
    for (int i = 0; query[0] && i < vid_ct; i++)
    {
        if (!has_show(&vids[i]) || !text_match(names + vids[i].show, query))
            continue;
        for (k = 0; k < row_ct; k++)
        {
            const struct vid *o = &vids[rows[k] & ~SEARCH_SHOW];

            if (o->kind == vids[i].kind
                && !strcmp(names + o->show, names + vids[i].show))
                break;
        }
        if (k == row_ct)
            rows[row_ct++] = SEARCH_SHOW | i;
    }
    qsort(rows, row_ct, sizeof(*rows), compare_search);
    shows = row_ct;
    for (int i = 0; query[0] && i < vid_ct && row_ct < VIDEOS_MAX; i++)
        if (text_match(names + vids[i].title, query)
            || (vids[i].kind == VIDEO_KIND_MUSIC
                && text_match(names + vids[i].artist, query)))
            rows[row_ct++] = i;
    qsort(rows + shows, row_ct - shows, sizeof(*rows), compare_search);
    return MIN(row_ct, db_search_max_results());
}

/* The letters search_scan() would find something with, over the same names */
static uint64_t search_letters(const char *before, const char *after,
                               uint64_t want, void *ctx)
{
    uint64_t found = 0;
    (void)ctx;

    for (int i = 0; i < vid_ct && (found & want) != want; i++)
    {
        found |= search_letters_in(names + vids[i].title, before, after);
        if (has_show(&vids[i]))
            found |= search_letters_in(names + vids[i].show, before, after);
        if (vids[i].kind == VIDEO_KIND_MUSIC)
            found |= search_letters_in(names + vids[i].artist, before, after);
    }
    return found;
}

static const char *search_row(int i, void *ctx)
{
    static char buffer[MAX_PATH];
    const struct vid *v = &vids[rows[i] & ~SEARCH_SHOW];
    (void)ctx;

    if (rows[i] & SEARCH_SHOW)
        return names + v->show;
    if (v->kind == VIDEO_KIND_MUSIC && names[v->artist])
    {
        snprintf(buffer, sizeof(buffer), "%s - %s", names + v->artist,
                 names + v->title);
        return buffer;
    }
    return names + v->title;
}

static const struct bitmap *search_icon(int i, void *ctx)
{
    (void)ctx;
    return rows[i] & SEARCH_SHOW ? &bm_podbox_icon_album
                                 : &bm_podbox_icon_track;
}

/* Search until a show or a video is chosen: a video's path into `path`, or
 * for a show the list to open into *next, its name in show_shown; or the
 * box is left, `path` empty and *next LEFT. A GO_TO_* code. */
static int search_videos(char *path, size_t size, int *next)
{
    static const struct search_provider provider = {
        .activity = ACTIVITY_DB_SEARCH,
        .scan     = search_scan,
        .row_text = search_row,
        .row_icon = search_icon,
    };
    struct search_provider p = provider;
    int chosen;

    p.title = str(LANG_DB_SEARCH);
    if (global_settings.db_search_restrict_letters)
        p.letters = search_letters;
    path[0] = '\0';
    *next = LEFT;
    if (!claim())
    {
        splash(HZ * 2, ID2P(LANG_OUT_OF_MEMORY));
        return GO_TO_PREVIOUS;
    }
    load();
    chosen = search_dialog_run(&p, NULL, search_text, sizeof(search_text));
    if (chosen >= 0)
    {
        const struct vid *v = &vids[rows[chosen] & ~SEARCH_SHOW];

        if (rows[chosen] & SEARCH_SHOW)
        {
            strmemccpy(show_shown, names + v->show, sizeof(show_shown));
            *next = v->kind == VIDEO_KIND_TV ? open_show() : V_PODCAST_EPS;
        }
        else
            strmemccpy(path, names + v->path, size);
    }
    release();
    return chosen == SEARCH_USB ? GO_TO_ROOT : GO_TO_PREVIOUS;
}

/* ------------------------------------------------------------------ *
 * the way in                                                         *
 * ------------------------------------------------------------------ */

/* Where a list goes back to */
static enum view parent(enum view view)
{
    switch (view)
    {
        case V_SEASONS:     return V_SHOWS;
        case V_EPISODES:    return season_shown ? V_SEASONS : V_SHOWS;
        case V_PODCAST_EPS: return V_PODCASTS;
        default:            return V_TOP;
    }
}

int video_shelf_run(void)
{
    static char path[MAX_PATH];
    /* the cursor in each list, kept while a deeper one is open */
    int sel[V_SEARCH + 1] = { 0 };
    int ret, next;

    push_current_activity(ACTIVITY_VIDEOSHELF);
    showing = V_TOP;
    while (1)
    {
        if (!claim())
        {
            splash(HZ * 2, ID2P(LANG_OUT_OF_MEMORY));
            ret = GO_TO_PREVIOUS;
            break;
        }
        ret = show(path, sizeof(path), &sel[showing], &next);
        release();

        if (path[0])
        {
            /* the player takes the whole screen and the buffer back */
#ifdef HAVE_VIDEO_PLAYER
            ret = video_viewer(path);
#else
            splash(HZ * 2, "No video player here");
            ret = GO_TO_PREVIOUS;
#endif
            if (ret == GO_TO_ROOT || ret == GO_TO_WPS)
                break;
            continue;
        }
        if (ret == GO_TO_ROOT || ret == GO_TO_WPS)
            break;
        if (next == LEFT)
        {
            if (showing == V_TOP)
                break;
            showing = parent(showing);
            continue;
        }
        if (next == V_SEARCH)
        {
            /* a video plays and the box comes back; a show opens */
            while ((ret = search_videos(path, sizeof(path), &next))
                       != GO_TO_ROOT && path[0])
            {
#ifdef HAVE_VIDEO_PLAYER
                ret = video_viewer(path);
#else
                splash(HZ * 2, "No video player here");
#endif
                if (ret == GO_TO_ROOT || ret == GO_TO_WPS)
                    break;
            }
            path[0] = '\0';
            if (ret == GO_TO_ROOT || ret == GO_TO_WPS)
                break;
            if (next != LEFT)
            {
                sel[next] = 0;
                showing = next;
            }
            continue;
        }
        if (next != (int)showing)
        {
            sel[next] = 0;
            showing = next;
        }
    }
    pop_current_activity();
    return ret == GO_TO_ROOT || ret == GO_TO_WPS ? ret : GO_TO_PREVIOUS;
}

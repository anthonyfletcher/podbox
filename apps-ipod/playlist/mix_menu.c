/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Holding Select on a decade, a genre, a mood or a journey: add it to the
 * radio or take it off, and save the list it plays as a playlist.
 *
 * Parts: the rows, which depend on the band and the variation setting;
 * save(), which writes the list to the playlist folder under the mix's name
 * as Playback Report's Save Top 100 does, leaving what plays alone; and
 * mix_menu(), the list itself.
 ****************************************************************************/

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "string-extra.h"
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "file.h"
#include "dir.h"
#include "lang.h"
#include "settings/settings.h"
#include "database/tagcache.h"
#include "database/sound_mix.h"
#include "system/strutil.h"
#include "widgets/list.h"
#include "widgets/splash.h"
#include "widgets/yesno.h"
#include "system/activity.h"
#include "playlist/catalog.h"
#include "playlist/stations.h"
#include "playlist/mix_menu.h"

enum { ROW_ADD, ROW_REMOVE, ROW_SAVE, ROW_MOVE, ROW_HIDE };

static int rows[4];

static const char *row_name(int n, void *data, char *buf, size_t size)
{
    (void)data;
    (void)buf;
    (void)size;
    switch (rows[n])
    {
    case ROW_MOVE:
        return str(LANG_MOVE);
    case ROW_HIDE:
        return str(LANG_HIDE);
    case ROW_ADD:
        return str(LANG_ADD_AS_STATION);
    case ROW_REMOVE:
        return str(LANG_REMOVE_AS_STATION);
    default:
        return str(LANG_SAVE_AS_PLAYLIST);
    }
}

static void save(const char *name, int (*build)(void *data, uint64_t *keys),
                 void *data)
{
    static uint64_t keys[SOUND_MIX_MAX];
    static char dir[MAX_PATH], file[MAX_PATH], tmp[MAX_PATH], path[MAX_PATH];
    static char base[64];
    static struct tagcache_search tcs;
    int n, i, fd, written = 0;
    bool ok = true;

    catalog_get_directory(dir, sizeof(dir));
    /* A genre's name may hold a character a file name cannot */
    strmemccpy(base, name, sizeof(base));
    fix_path_part(base, 0, strlen(base));
    snprintf(file, sizeof(file), "%s/%s.m3u8", dir, base);
    /* "Rock" or "1990s" may well be the listener's own playlist */
    if (file_exists(file) && !yesno_pop(ID2P(LANG_REALLY_OVERWRITE)))
        return;

    splash(0, ID2P(LANG_WAIT));
    n = build(data, keys);
    if (n <= 0)
    {
        splash(HZ * 2, ID2P(LANG_SOUND_MIX_NONE));
        return;
    }

    if (!dir_exists(dir))
        mkdir(dir);
    if (!tagcache_search(&tcs, tag_filename))
    {
        splash(HZ, ID2P(LANG_TAGCACHE_BUSY));
        return;
    }
    /* Written whole beside it and renamed over it, so a failed save leaves
     * the old playlist as it was */
    snprintf(tmp, sizeof(tmp), "%s.new", file);
    fd = open_utf8(tmp, O_CREAT | O_WRONLY | O_TRUNC);
    if (fd >= 0)
    {
        cpu_boost(true);
        for (i = 0; i < n && ok; i++)
        {
            int idx_id = tagcache_find_key(keys[i]);

            if (idx_id < 0
                || !tagcache_retrieve(&tcs, idx_id, tag_filename, path,
                                      sizeof(path)))
                continue;
            ok = fdprintf(fd, "%s\n", path) > 0;
            written += ok;
        }
        cpu_boost(false);
        if (close(fd) < 0)
            ok = false;
        /* Not a file of nothing left lying in the playlists */
        if (!ok || written == 0 || rename(tmp, file) < 0)
        {
            remove(tmp);
            written = 0;
        }
    }
    tagcache_search_finish(&tcs);

    if (written > 0)
        splashf(HZ * 2, str(LANG_MIX_SAVED), written, base);
    else
        splash(HZ * 2, ID2P(LANG_FAILED));
}

bool mix_menu(const char *name, int kind, uint32_t id, int vary,
              int (*build)(void *data, uint64_t *keys), void *data)
{
    return mix_menu_rows(name, kind, id, vary, build, data, NULL);
}

bool mix_menu_rows(const char *name, int kind, uint32_t id, int vary,
                   int (*build)(void *data, uint64_t *keys), void *data,
                   int *chosen)
{
    struct simplelist_info info;
    int n_rows = 0, on = -1, add = -1;
    bool to_root;

    if (chosen)
    {
        *chosen = 0;
        rows[n_rows++] = ROW_MOVE;
        rows[n_rows++] = ROW_HIDE;
    }

    if (kind >= 0 && stations_offered())
    {
        stations_load();
        on = stations_find(kind, id);
        if (on < 0)
            add = stations_addable_find(kind, id);
        if (on >= 0)
            rows[n_rows++] = ROW_REMOVE;
        else if (add != -1)
            rows[n_rows++] = ROW_ADD;
    }
    if (vary != MIX_VARY_VARIABLE)
        rows[n_rows++] = ROW_SAVE;
    if (n_rows == 0)
        return false;

    simplelist_info_init(&info, (char *)name, n_rows, NULL);
    info.get_name = row_name;
    /* A context menu's look, not that of the list it opens over */
    push_current_activity(ACTIVITY_CONTEXTMENU);
    to_root = simplelist_show_list(&info);
    if (get_current_activity() == ACTIVITY_CONTEXTMENU)
        pop_current_activity();
    if (to_root)
        return true;
    if (info.selection < 0)
        return false;

    switch (rows[info.selection])
    {
    case ROW_MOVE:
        *chosen = MIX_MOVE;
        break;
    case ROW_HIDE:
        *chosen = MIX_HIDE;
        break;
    case ROW_ADD:
        if (add == -2)
            splash(HZ, ID2P(LANG_STATIONS_FULL));
        else
            stations_add(add);
        break;
    case ROW_REMOVE:
        if (yesno_pop(str(LANG_REMOVE_STATION)))
            stations_remove(on);
        break;
    default:
        save(name, build, data);
        break;
    }
    return false;
}

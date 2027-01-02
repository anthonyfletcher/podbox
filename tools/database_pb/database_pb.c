/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Brings the player's database up to date from a desktop, against a mounted
 * player.
 *
 * The player does this itself -- Library > Maintenance > Update Now -- but a
 * scan reads every new file's tags over its own disk, which on a large
 * library takes a long while. This is the same code doing the same work: it
 * compiles apps-ipod's tagcache.c, so the files it writes are the files the
 * player would have written, play counts and all, and the player loads them
 * as its own.
 *
 * File paths go through the simulator's filesystem layer, rooted at the
 * player, so "/Music/x.flac" here is the string the player stores. The
 * player's own settings decide what is scanned and how, so they are read from
 * its config.cfg rather than taken from the command line.
 *
 * Parts, in order:
 *   - finding the player
 *   - the player's settings
 *   - the run
 ****************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#endif
#include "config.h"
#include "file.h"
#include "dir.h"
#include "pathfuncs.h"
#include "pb_player.h"
#include "system/library_files.h"
#include "database/libfile.h"
#include "database/tagcache.h"
#include "settings/settings.h"
#include "database_pb.h"

/* The simulator's filesystem layer maps every path under this. */
extern const char *sim_root_dir;
const char *sim_root_dir = ".";

int database_pb_verbose;
bool database_pb_rebuild;
bool database_pb_progress_lines;

/* ------------------------------------------------------------------ *
 * finding the player                                                 *
 * ------------------------------------------------------------------ */

static void usage(void)
{
    printf(
"database_pb -- bring a mounted player's database up to date\n"
"\n"
"  database_pb [--rebuild | --export | --check] [-v] [--progress]\n"
"              [--target NAME] [player root]\n"
"\n"
"  [player root]  where the player is mounted: the folder holding .rockbox.\n"
"                 Left out, the first drive with a .rockbox folder is used.\n"
"  --rebuild      build the database again from nothing, as Rebuild does on\n"
"                 the player. Play counts, ratings and positions are kept.\n"
"  --export       write play counts, ratings and play figures to\n"
"                 /.rockbox/database_changelog.txt, as Export Modifications\n"
"                 does on the player, and change nothing else. Paths start\n"
"                 with the volume, /<HDD0>/ on an iPod, and lastplayed\n"
"                 counts plays, not time.\n"
"  --check        say only whether the player's library is in the layout\n"
"                 this tool writes, for a program to read: \"@check ok\",\n"
"                 \"@check firmware-older\" or \"@check firmware-newer\".\n"
"  --target NAME  the player, when its .rockbox/rockbox-info.txt does not\n"
"                 say: ipod6g, ipodvideo, ipod4g, ipodcolor, ipodmini1g or\n"
"                 erosqnative.\n"
"  -v             list each file that is new, changed, gone or unreadable\n"
"  --progress     report progress for a program to read, a few times a\n"
"                 second: \"@progress <stage> <done> <total> <folder>\",\n"
"                 total 0 when unknown. Stages: check, read, write, finish,\n"
"                 save.\n");
}

#ifdef _WIN32
/* A drive with a .rockbox directory at its root is a player */
static const char *find_player(void)
{
    static char found[4];

    for (char c = 'C'; c <= 'Z'; c++)
    {
        char probe[32];
        DWORD attr;

        snprintf(probe, sizeof(probe), "%c:\\.rockbox", c);
        attr = GetFileAttributesA(probe);
        if (attr != INVALID_FILE_ATTRIBUTES
            && (attr & FILE_ATTRIBUTE_DIRECTORY))
        {
            snprintf(found, sizeof(found), "%c:\\", c);
            printf("Found a player on %s\n", found);
            return found;
        }
    }
    printf("No player found. Name where it is mounted, for example:\n"
           "  database_pb E:\\\n");
    return NULL;
}
#else
static const char *find_player(void)
{
    printf("Name where the player is mounted, for example:\n"
           "  database_pb /media/ipod\n");
    return NULL;
}
#endif

/* The layout format.dat records, or 0 */
static int layout(void)
{
    struct libfile_header h;
    int fd = open(LIB_FORMAT_FILE, O_RDONLY);
    int n;

    if (fd < 0)
        return 0;
    n = read(fd, &h, sizeof(h));
    close(fd);
    return n == (int)sizeof(h) && h.magic == LIB_FORMAT_MAGIC ? h.version : 0;
}

/* ------------------------------------------------------------------ *
 * the player's settings                                              *
 * ------------------------------------------------------------------ */

/* Only the three that change what a scan stores: where it looks, whether a
 * folder's year overrides the tag, and whether the iPod games' sounds are
 * left out. Anything else in the file is the player's business. */
static void read_settings(void)
{
    static char text[64 * 1024];
    int fd = open("/.rockbox/config.cfg", O_RDONLY);
    char *line, *next;
    int n;

    strcpy((char *)global_settings.tagcache_scan_paths, "/");
    global_settings.year_from_folder = false;
    global_settings.skip_ipod_games = true;
    if (fd < 0)
        return;
    /* open() is the simulator's, whose descriptors are its own: a stdio
     * stream cannot be made from one */
    n = read(fd, text, sizeof(text) - 1);
    close(fd);
    if (n <= 0)
        return;
    text[n] = '\0';
    for (line = text; line != NULL; line = next)
    {
        char *v, *end;

        next = strchr(line, '\n');
        if (next != NULL)
            *next++ = '\0';
        line[strcspn(line, "\r")] = '\0';
        v = strchr(line, ':');
        if (v == NULL)
            continue;
        *v++ = '\0';
        while (*v == ' ')
            v++;
        end = v + strlen(v);
        while (end > v && end[-1] == ' ')
            *--end = '\0';

        if (!strcmp(line, "database scan paths") && *v)
            snprintf((char *)global_settings.tagcache_scan_paths,
                     sizeof(global_settings.tagcache_scan_paths), "%s", v);
        else if (!strcmp(line, "year from folder"))
            global_settings.year_from_folder = !strcmp(v, "on");
        else if (!strcmp(line, "skip ipod games"))
            global_settings.skip_ipod_games = !strcmp(v, "on");
    }
}

/* The tracks the database now holds. The master's own count, and a search of
 * the filenames, both include the entries an update marked deleted; a numeric
 * search walks the master and skips them. */
static int count_tracks(void)
{
    static char buf[TAGCACHE_BUFSZ];
    struct tagcache_search tcs;
    int n = 0;

    if (!tagcache_search(&tcs, tag_length))
        return 0;
    while (tagcache_get_next(&tcs, buf, sizeof(buf)))
        n++;
    tagcache_search_finish(&tcs);
    return n;
}

/* What the run did. A rebuild reads everything as new, so only its total
 * means anything. */
static void report(int tracks, long secs)
{
    const struct tagcache_stat *s = tagcache_get_stat();

    if (secs < 60)
        printf("Done in %ld s. ", secs);
    else
        printf("Done in %ld min %ld s. ", secs / 60, secs % 60);
    if (database_pb_rebuild)
        printf("%d tracks.\n", tracks);
    else
        printf("%d tracks: %d new, %d changed, %d gone.\n", tracks,
               s->scan_added, s->scan_changed, s->scan_removed);
    if (s->scan_unreadable > 0)
        printf("%d music files could not be read%s.\n", s->scan_unreadable,
               database_pb_verbose ? "" : "; -v lists them");
    if (database_pb_progress_lines)
        printf("@summary tracks=%d added=%d changed=%d removed=%d "
               "unreadable=%d rebuilt=%d\n", tracks,
               database_pb_rebuild ? tracks : s->scan_added,
               database_pb_rebuild ? 0 : s->scan_changed,
               database_pb_rebuild ? 0 : s->scan_removed,
               s->scan_unreadable, database_pb_rebuild ? 1 : 0);
}

/* ------------------------------------------------------------------ *
 * the run                                                            *
 * ------------------------------------------------------------------ */

int main(int argc, char **argv)
{
    const char *target = NULL;
    const char *player = NULL;
    bool export = false;
    bool check = false;
    time_t t0;
    int tracks;
    bool ok;

    setvbuf(stdout, NULL, _IONBF, 0);
    /* As the player does at boot: the scan names its root "/<HDD0>" from
     * these, and stores that in every path */
    init_volume_names();

    for (int i = 1; i < argc; i++)
    {
        if (!strcmp(argv[i], "--rebuild"))
            database_pb_rebuild = true;
        else if (!strcmp(argv[i], "--export"))
            export = true;
        else if (!strcmp(argv[i], "--check"))
            check = true;
        else if (!strcmp(argv[i], "-v"))
            database_pb_verbose = 1;
        else if (!strcmp(argv[i], "--target") && i + 1 < argc)
            player = argv[++i];
        else if (!strcmp(argv[i], "--progress"))
            database_pb_progress_lines = true;
        else if (argv[i][0] == '-')
        {
            usage();
            return 1;
        }
        else
            target = argv[i];
    }
    if (export && database_pb_rebuild)
    {
        usage();
        return 1;
    }

    if (target == NULL && (target = find_player()) == NULL)
        return 1;
    sim_root_dir = target;

    if (!dir_exists("/.rockbox"))
    {
        printf("No .rockbox in %s -- is that the player's root?\n", target);
        return 1;
    }
    if (check)
    {
        int l = layout();

        printf("@check %s\n", l == LIBRARY_FORMAT ? "ok"
                              : l < LIBRARY_FORMAT ? "firmware-older"
                              : "firmware-newer");
        return l == LIBRARY_FORMAT ? 0 : 3;
    }
    if (!pb_player_set(player))
    {
        if (player != NULL)
            printf("%s is not a player this tool knows. It knows %s.\n",
                   player, pb_player_targets());
        else
            printf("No Target in %s/.rockbox/rockbox-info.txt to say which "
                   "player this is.\nName it with --target: %s.\n",
                   target, pb_player_targets());
        return 1;
    }

    /* A player still on an older layout moves its database at its next
     * boot, over whatever this would write; one on a newer layout keeps its
     * files in a way this build does not know. */
    if (layout() != LIBRARY_FORMAT)
    {
        if (layout() < LIBRARY_FORMAT)
            printf("This player has not started on this firmware yet.\n"
                   "Start it once, then run this again.\n");
        else
            printf("This player runs newer firmware than this tool.\n"
                   "Update the PodBox Installer.\n");
        return 1;
    }

    if (export)
    {
        if (!tagcache_tool_export())
        {
            printf("The play figures could not be written.\n");
            return 1;
        }
        printf("Wrote /.rockbox/database_changelog.txt on %s\n", target);
        return 0;
    }

    read_settings();

    mkdir(LIB_DIR);
    mkdir(LIB_DB_DIR);

    printf("%s the database on %s\n",
           database_pb_rebuild ? "Rebuilding" : "Updating", target);
    printf("Music in %s%s%s\n", global_settings.tagcache_scan_paths,
           global_settings.year_from_folder ? ", years from folder names" : "",
           global_settings.skip_ipod_games ? ", iPod games left out" : "");
    t0 = time(NULL);
    ok = tagcache_tool_run(database_pb_rebuild);
    tracks = ok ? count_tracks() : 0;
    database_pb_progress_end();

    if (!ok)
    {
        printf("The database could not be brought up to date.\n");
        return 1;
    }
    report(tracks, (long)(time(NULL) - t0));
    printf("Eject the player. It restarts itself to load the new database.\n");
    return 0;
}

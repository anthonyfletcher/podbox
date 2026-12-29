/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The mounted player as macOS and Linux show it, for soundscan, database_pb
 * and artcache_pb.
 *
 * The player stores a file's time as its FAT entry's local time read as if
 * it were UTC. Both systems turn that local time into UTC with one fixed
 * offset rather than the summer-time rule of the file's own date, so taking
 * the same offset back off gives the player's number:
 *
 *   - macOS: the offset mount_msdos read from gettimeofday() when the volume
 *     was mounted, shared by every FAT volume. A summer-time change since the
 *     mount leaves every file an hour off until the player is remounted.
 *   - Linux: the mount's time_offset= or tz=UTC if it has one, otherwise the
 *     kernel's timezone, which is 0 unless the clock keeps local time.
 *
 * Parts, in order:
 *   - finding the player
 *   - its file times
 ****************************************************************************/

#ifndef _WIN32

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/time.h>
#ifdef __linux__
#include <unistd.h>
#include <sys/syscall.h>
#endif
#include "player_mount.h"

#define MAX_FOUND 8

static int is_player(const char *dir)
{
    char probe[PATH_MAX];
    struct stat st;

    snprintf(probe, sizeof probe, "%s/.rockbox", dir);
    return stat(probe, &st) == 0 && S_ISDIR(st.st_mode);
}

/* Each folder directly in parent that holds a player, added to found */
static int scan(const char *parent, char found[][PATH_MAX], int n)
{
    DIR *d = opendir(parent);
    struct dirent *e;

    if (d == NULL)
        return n;
    while ((e = readdir(d)) != NULL && n < MAX_FOUND)
    {
        if (e->d_name[0] == '.')
            continue;
        snprintf(found[n], PATH_MAX, "%s/%s", parent, e->d_name);
        if (is_player(found[n]))
            n++;
    }
    closedir(d);
    return n;
}

const char *player_mount_find(const char *tool)
{
    static char found[MAX_FOUND][PATH_MAX];
    int n = 0;
#ifdef __APPLE__
    const char *example = "/Volumes/IPOD";

    n = scan("/Volumes", found, n);
#else
    const char *example = "/media/$USER/IPOD";
    const char *user = getenv("USER");
    char dir[PATH_MAX];

    if (user != NULL)
    {
        snprintf(dir, sizeof dir, "/media/%s", user);
        n = scan(dir, found, n);
        snprintf(dir, sizeof dir, "/run/media/%s", user);
        n = scan(dir, found, n);
    }
    n = scan("/media", found, n);
    n = scan("/mnt", found, n);
#endif

    if (n == 1)
    {
        printf("Found a player on %s\n", found[0]);
        return found[0];
    }
    if (n == 0)
        printf("No player found. Connect it, wait for it to be mounted,\n"
               "or name where it is mounted:\n  %s %s\n", tool, example);
    else
    {
        printf("More than one player is mounted -- name the one you mean:\n");
        for (int i = 0; i < n; i++)
            printf("  %s %s\n", tool, found[i]);
    }
    return NULL;
}

#ifdef __linux__
/* mountinfo writes a space in a path as \040 */
static void unescape(char *s)
{
    char *out = s;

    while (*s)
    {
        if (s[0] == '\\' && s[1] >= '0' && s[1] <= '3' &&
            s[2] >= '0' && s[2] <= '7' && s[3] >= '0' && s[3] <= '7')
        {
            *out++ = (char)((s[1] - '0') * 64 + (s[2] - '0') * 8 +
                            (s[3] - '0'));
            s += 4;
        }
        else
            *out++ = *s++;
    }
    *out = '\0';
}

/* The superblock options of the mount holding path, into opts */
static void mount_options(const char *path, char *opts, size_t size)
{
    char line[4096];
    size_t best = 0;
    FILE *f = fopen("/proc/self/mountinfo", "r");

    opts[0] = '\0';
    if (f == NULL)
        return;
    while (fgets(line, sizeof line, f))
    {
        /* id parent major:minor root mountpoint options ... - type source
         * superoptions */
        char *field = line, *mnt = NULL, *dash;
        size_t len;

        for (int i = 0; i < 4 && field; i++)
            field = strchr(field, ' ') ? strchr(field, ' ') + 1 : NULL;
        dash = strstr(line, " - ");
        if (field == NULL || dash == NULL)
            continue;
        mnt = field;
        *strchr(mnt, ' ') = '\0';
        unescape(mnt);
        len = strlen(mnt);
        if (strncmp(path, mnt, len) != 0 ||
            (path[len] != '/' && path[len] != '\0' && len > 1) || len < best)
            continue;
        best = len;
        /* type, source, then the options */
        field = dash + 3;
        for (int i = 0; i < 2 && field; i++)
            field = strchr(field, ' ') ? strchr(field, ' ') + 1 : NULL;
        if (field == NULL)
            continue;
        snprintf(opts, size, ",%s", field);
        opts[strcspn(opts, "\n")] = '\0';
    }
    fclose(f);
}

long player_mount_time_shift(const char *root)
{
    char path[PATH_MAX], opts[1024];
    const char *offset;
    struct timezone tz = { 0, 0 };

    if (realpath(root, path) != NULL)
    {
        mount_options(path, opts, sizeof opts);
        offset = strstr(opts, ",time_offset=");
        if (offset != NULL)
            return atol(offset + 13) * 60;
        if (strstr(opts, ",tz=UTC") != NULL)
            return 0;
    }
    /* glibc's gettimeofday() leaves the timezone zero; the kernel's own call
     * reports the one vfat uses */
    syscall(SYS_gettimeofday, NULL, &tz);
    return -tz.tz_minuteswest * 60L;
}
#else
long player_mount_time_shift(const char *root)
{
    struct timeval tv;
    struct timezone tz = { 0, 0 };

    (void)root;
    /* mount_msdos's own sum */
    gettimeofday(&tv, &tz);
    return -(tz.tz_minuteswest * 60L - (tz.tz_dsttime ? 3600 : 0));
}
#endif

#endif /* !_WIN32 */

/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The player a desktop tool is working on: see pb_player.h.
 ****************************************************************************/

#include <string.h>
#include "config.h"
#include "file.h"
#include "pb_player.h"

/* LCD_WIDTH and LCD_HEIGHT from each player's firmware/export/config/ */
static const struct pb_player players[] =
{
    { "ipod6g",      320, 240, "HDD" },
    { "ipodvideo",   320, 240, "HDD" },
    { "ipod4g",      160, 128, "HDD" },
    { "ipodcolor",   220, 176, "HDD" },
    { "ipodmini1g",  138, 110, "HDD" },
    { "erosqnative", 320, 240, "microSD" },
};

static const struct pb_player compiled =
{
    "", LCD_WIDTH, LCD_HEIGHT,
#if CONFIG_STORAGE_HAS(SD)
    "microSD"
#else
    "HDD"
#endif
};

static const struct pb_player *current = &compiled;

/* The Target line of /.rockbox/rockbox-info.txt, or NULL. open() is the
 * simulator's, whose descriptors are its own: no stdio stream. */
static const char *info_target(void)
{
    static char text[2048];
    char *line, *next;
    int fd = open("/.rockbox/rockbox-info.txt", O_RDONLY);
    int n;

    if (fd < 0)
        return NULL;
    n = read(fd, text, sizeof(text) - 1);
    close(fd);
    if (n <= 0)
        return NULL;
    text[n] = '\0';
    for (line = text; line != NULL; line = next)
    {
        next = strchr(line, '\n');
        if (next != NULL)
            *next++ = '\0';
        line[strcspn(line, "\r")] = '\0';
        if (!strncmp(line, "Target: ", 8))
            return line + 8;
    }
    return NULL;
}

bool pb_player_set(const char *target)
{
    if (target == NULL && (target = info_target()) == NULL)
        return false;
    for (size_t i = 0; i < sizeof(players) / sizeof(players[0]); i++)
    {
        if (!strcmp(players[i].target, target))
        {
            current = &players[i];
            return true;
        }
    }
    return false;
}

const struct pb_player *pb_player(void)
{
    return current;
}

const char *pb_player_targets(void)
{
    return "ipod6g, ipodvideo, ipod4g, ipodcolor, ipodmini1g, erosqnative";
}

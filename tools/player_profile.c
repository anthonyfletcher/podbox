/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The six players' differences, for the desktop tools. See player_profile.h.
 ****************************************************************************/
#include <stdio.h>
#include <string.h>
#include "config.h"
#include "file.h"
#include "player_profile.h"

/* The first line of a zip's rockbox-info.txt is "Target: <name>" */
#define INFO_FILE "/.rockbox/rockbox-info.txt"

static const struct player_profile profiles[] =
{
    { "erosqnative", 320, 240, "microSD", true,  true  },
    { "ipod6g",      320, 240, "HDD",     true,  false },
    { "ipodvideo",   320, 240, "HDD",     false, false },
    { "ipodcolor",   220, 176, "HDD",     false, false },
    { "ipod4g",      160, 128, "HDD",     false, false },
    { "ipodmini1g",  138, 110, "HDD",     false, false },
};

#ifdef CODEC_AAC_SBR_DEC
#define BUILD_SBR true
#else
#define BUILD_SBR false
#endif
#ifdef HAVE_FPU
#define BUILD_VTX true
#else
#define BUILD_VTX false
#endif

/* The player the build is for, whose codecs soundscan loads: what a tool
 * that reads no profile, as soundscan does not, behaves as */
static const struct player_profile build_player =
{
    "", LCD_WIDTH, LCD_HEIGHT, "", BUILD_SBR, BUILD_VTX
};

const struct player_profile *player = &build_player;

bool player_profile_load(void)
{
    char text[256];
    const char *name;
    int fd = open(INFO_FILE, O_RDONLY);
    int n = fd < 0 ? -1 : read(fd, text, sizeof(text) - 1);
    unsigned int i;

    if (fd >= 0)
        close(fd);
    if (n <= 0)
    {
        printf("No %s on the player -- install PodBox on it first.\n",
               INFO_FILE);
        return false;
    }
    text[n] = '\0';
    text[strcspn(text, "\r\n")] = '\0';
    name = strncmp(text, "Target: ", 8) ? "" : text + 8;

    for (i = 0; i < sizeof(profiles) / sizeof(profiles[0]); i++)
    {
        if (!strcmp(name, profiles[i].target))
        {
            if (profiles[i].vtx && !BUILD_VTX)
            {
                printf("This build cannot read every file the %s plays. "
                       "Use the tools from the Tools release.\n", name);
                return false;
            }
            player = &profiles[i];
            player_volume_names(player->storage);
            return true;
        }
    }
    printf("This tool does not know the player %s names \"%s\".\n",
           INFO_FILE, name);
    return false;
}

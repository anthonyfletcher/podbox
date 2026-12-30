/* The metadata readers' format table for the desktop tools, built with every
 * format the H2 plays; on a player without one of them, a file of that kind
 * is not music, as on the player itself. */
#define probe_file_format probe_file_format_all
#include "../lib/rbcodec/metadata/metadata.c"
#undef probe_file_format

#include "player_profile.h"

unsigned int probe_file_format(const char *filename)
{
    unsigned int afmt = probe_file_format_all(filename);

#ifdef HAVE_FPU
    if (afmt == AFMT_VTX && !player->vtx)
        return AFMT_UNKNOWN;
#endif
    return afmt;
}

/* The AAC reader as a player with the SBR decoder has it, which plays an
 * HE-AAC file at its full rate, and the entry point that sends each file to
 * this kind or to aac_core.c's, by the player in hand. */
#include "config.h"
#ifndef CODEC_AAC_SBR_DEC
#define CODEC_AAC_SBR_DEC
#endif

#define get_aac_metadata get_aac_metadata_full
#define get_mp4_metadata get_mp4_metadata_full
#include "../lib/rbcodec/metadata/aac.c"
#undef get_aac_metadata

#include "player_profile.h"

bool get_aac_metadata_core(int fd, struct mp3entry *id3);

bool get_aac_metadata(int fd, struct mp3entry *id3)
{
    return player->aac_sbr ? get_aac_metadata_full(fd, id3)
                           : get_aac_metadata_core(fd, id3);
}

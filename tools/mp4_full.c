/* The MP4 reader as a player with the SBR decoder has it, which plays an
 * HE-AAC file at its full rate, and the entry point that sends each file to
 * this kind or to mp4_core.c's, by the player in hand. The chapters are the
 * same in both. */
#include "config.h"
#ifndef CODEC_AAC_SBR_DEC
#define CODEC_AAC_SBR_DEC
#endif

#define get_mp4_metadata get_mp4_metadata_full
#include "../lib/rbcodec/metadata/mp4.c"
#undef get_mp4_metadata

#include "player_profile.h"

bool get_mp4_metadata_core(int fd, struct mp3entry *id3);

bool get_mp4_metadata(int fd, struct mp3entry *id3)
{
    return player->aac_sbr ? get_mp4_metadata_full(fd, id3)
                           : get_mp4_metadata_core(fd, id3);
}

/* The MP4 reader as a player without the SBR decoder has it, which plays
 * only an HE-AAC file's core, at half the rate. mp4_full.c is the other kind,
 * and chooses between the two. */
#include "config.h"
#undef CODEC_AAC_SBR_DEC

#define get_mp4_metadata get_mp4_metadata_core
#define mp4_read_chapters mp4_read_chapters_core
#include "../lib/rbcodec/metadata/mp4.c"

/* The AAC reader as a player without the SBR decoder has it, which plays
 * only an HE-AAC file's core, at half the rate. aac_full.c is the other kind,
 * and chooses between the two. */
#include "config.h"
#undef CODEC_AAC_SBR_DEC

#define get_aac_metadata get_aac_metadata_core
#define get_mp4_metadata get_mp4_metadata_core
#include "../lib/rbcodec/metadata/aac.c"

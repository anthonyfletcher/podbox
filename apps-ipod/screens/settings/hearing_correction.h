/***************************************************************************
 * GNU General Public License (version 2+)
 * Interface to hearing_correction.c.
 ****************************************************************************/
#ifndef _HEARING_CORRECTION_H
#define _HEARING_CORRECTION_H

#include <stdbool.h>
#include "hearing_fit.h"

#define HEARING_FILE ROCKBOX_DIR "/hearing.txt"

/* A hearing test as kept: what each ear needed at each tone, tenths of a
 * dB, and the 1 kHz tone heard again at the end of each ear */
struct hearing_result
{
    int thr[HEARING_EARS][HEARING_TONES];
    int retest[HEARING_EARS];
    char correction[48];        /* Headphone Correction during it, or "" */
    int year, month, day;
};

/* The kept test, read from HEARING_FILE the first time; NULL for none */
const struct hearing_result *hearing_result(void);

/* Keeps a test in place of any other: written, and its filters made on the
 * background thread for every strength, the one set first */
void hearing_keep(const struct hearing_result *r);

/* Plays Hearing Correction as global_settings has it */
void hearing_apply(void);
/* The setting's callback */
void hearing_correction_set(int strength);
/* Once the background thread is up */
void hearing_start(void);

/* The largest boost a result gives at a strength, tenths of a dB, with the
 * ear and the tone it is at */
int hearing_most_boost(const struct hearing_result *r, int strength,
                       int *ear, int *tone);
/* The precut playing, tenths of a dB, which the volume makes up */
int hearing_precut(void);
/* Whether the 1 kHz retest of either ear disagreed with the first by more
 * than 6 dB */
bool hearing_varies(const struct hearing_result *r);

#endif

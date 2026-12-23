/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to radio_static.c: the tuner's static.
 ****************************************************************************/

#ifndef _RADIO_STATIC_H
#define _RADIO_STATIC_H

#include <stdbool.h>

/* Open it, heard only once its level is above 0; set how loud, 0 to 1000;
   fade it out and close it */
void radio_static_start(void);
void radio_static_level(int permille);
void radio_static_stop(void);
/* Mix a beep into the static, as beep_play() takes it: false, mixing
   nothing, unless the static is playing */
bool radio_static_beep(unsigned int frequency, unsigned int duration,
                       unsigned int amplitude);

#endif /* _RADIO_STATIC_H */

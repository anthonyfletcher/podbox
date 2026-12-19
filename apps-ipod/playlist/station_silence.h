/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to station_silence.c: stations skip a track's empty air.
 ****************************************************************************/

#ifndef _STATION_SILENCE_H
#define _STATION_SILENCE_H

/* Once, before the first station plays */
void station_silence_init(void);

/* Stop watching the track playing, before playback is moved to another:
 * a seek posted behind the move would land on the new track */
void station_silence_stop(void);

#endif

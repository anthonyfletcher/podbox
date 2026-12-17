/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to radio_static.c: the tuner's static.
 ****************************************************************************/

#ifndef _RADIO_STATIC_H
#define _RADIO_STATIC_H

/* Start it, silent; set how loud, 0 to 1000; fade it out and stop */
void radio_static_start(void);
void radio_static_level(int permille);
void radio_static_stop(void);

#endif /* _RADIO_STATIC_H */

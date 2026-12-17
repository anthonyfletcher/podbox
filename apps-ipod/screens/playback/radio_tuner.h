/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to radio_tuner.c: Playlists > Radio.
 ****************************************************************************/

#ifndef _RADIO_TUNER_H
#define _RADIO_TUNER_H

/* The tuner, until it is left. Returns the GO_TO_* the playlist catalogue
 * should take. */
int radio_tuner(void);

/* The needle, for the FM screen's tags; NULL while the tuner is not open */
struct radio_dial
{
    int freq;           /* tenths of a MHz */
    int station;        /* the preset heard, faintly or clear, or -1 */
    int signal;         /* 0 to 1000: how clear: 1000 once locked on */
};

const struct radio_dial *radio_tuner_dial(void);

#endif /* _RADIO_TUNER_H */

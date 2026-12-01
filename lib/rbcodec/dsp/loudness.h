/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Loudness Compensation: a bass lift that grows as the volume falls under a
 * reference, so quiet listening keeps the balance of loud listening.
 ****************************************************************************/
#ifndef LOUDNESS_H
#define LOUDNESS_H

/* Set the lift for a volume `under` dB below the reference; 0 turns the
 * stage off. Returns the stage's digital cut in tenths of a dB, which the
 * codec's analog volume must make up (sound_set_dsp_gain()). */
int dsp_loudness_set(int under);

#endif /* LOUDNESS_H */

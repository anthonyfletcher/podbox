/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * DSD to a USB DAC: which tracks go to the DAC as DSD, and each DAC's way
 * of taking it.
 ****************************************************************************/
#ifndef DSD_OUT_H
#define DSD_OUT_H

#include <stdbool.h>
#include "config.h"
#include "metadata.h"

#ifdef HAVE_USB_HOST_AUDIO
/* The mixer rate id3 plays at as DSD on the output playing now, 0 when it
 * is decoded to PCM */
unsigned long dsd_out_rate(const struct mp3entry *id3);
/* Whether rate is kept for DSD on the output playing now, so that PCM must
 * never play at it */
bool dsd_out_reserved_rate(unsigned long rate);
/* The Send DSD to DAC setting's callback */
void dsd_out_set_mode(int mode);

/* The DSD Output screen's side. The DAC connected now takes DSD as mode
 * (enum usb_dsd_mode) from its next start, which this asks for; -1 for the
 * rule's way. Until saved, it lasts until dsd_out_revert(). False, with
 * nothing changed, when the table of DACs is full. */
bool dsd_out_try(int mode);
/* The DAC's way as tried, -1 for the rule's */
int dsd_out_tried(void);
/* Whether the DAC's way as tried differs from the one saved */
bool dsd_out_unsaved(void);
/* Saves the ways as tried, false if the file cannot be written, or one
 * from a later version is kept */
bool dsd_out_save(void);
/* Back to the ways saved; whether any DAC's way as tried differed */
bool dsd_out_revert(void);
#else
static inline unsigned long dsd_out_rate(const struct mp3entry *id3)
{
    (void)id3;
    return 0;
}
static inline bool dsd_out_reserved_rate(unsigned long rate)
{
    (void)rate;
    return false;
}
#endif

#endif /* DSD_OUT_H */

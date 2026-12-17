/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to skin_radio.c: the FM screen's tags.
 ****************************************************************************/

#ifndef _SKIN_RADIO_H
#define _SKIN_RADIO_H

#include <stdbool.h>
#include "wps_internals.h"

/* The text of a radio tag (%tf, %Tn, %ty, ...), or NULL. 'offset' counts
 * presets on from the one tuned, as %Vp's lines do. */
const char *radio_skin_token(struct wps_token *token, int offset,
                             char *buf, int buf_size, int limit, int *intval);

/* %pb's needle on the band, or %tr's bar: false outside the tuner */
bool radio_skin_bar(int type, unsigned long *length, unsigned long *end);

/* %tP: the station marks across its box */
void radio_skin_marks(struct gui_wps *gwps, struct wps_data *data,
                      const struct station_marks *marks);

#endif /* _SKIN_RADIO_H */

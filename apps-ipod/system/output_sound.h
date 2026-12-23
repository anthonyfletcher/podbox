/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Which sound settings reach each external output.
 ****************************************************************************/
#ifndef OUTPUT_SOUND_H
#define OUTPUT_SOUND_H

#include <stdbool.h>
#include "config.h"

/* The external outputs that have a setting. The simulator has neither, and
 * takes both so Debug > Pretend Output can stand in for them there. */
#if defined(HAVE_USB_HOST_AUDIO) || defined(SIMULATOR)
#define HAVE_OUTPUT_SOUND_DAC
#endif
#if defined(USB_ENABLE_IAP) || defined(SIMULATOR)
#define HAVE_OUTPUT_SOUND_DOCK
#endif
#ifdef HAVE_BLUETOOTH
#define HAVE_OUTPUT_SOUND_BLUETOOTH
#endif
#if defined(HAVE_OUTPUT_SOUND_DAC) || defined(HAVE_OUTPUT_SOUND_DOCK) || \
    defined(HAVE_OUTPUT_SOUND_BLUETOOTH)
#define HAVE_OUTPUT_SOUND
#endif

/* usb_dac_sound, dock_sound and bluetooth_sound; the values are saved */
enum output_sound_choice
{
    OUTPUT_SOUND_SAME,      /* the headphones' listening settings */
    OUTPUT_SOUND_OWN,       /* a set of its own */
    OUTPUT_SOUND_OFF,       /* none of them */
};

enum output_sound_to
{
    OUTPUT_TO_HEADPHONES,
    OUTPUT_TO_USB_DAC,
    OUTPUT_TO_DOCK,         /* a dock or car taking the audio over USB */
    OUTPUT_TO_BLUETOOTH,
};

void output_sound_init(void);

/* UI thread: SYS_OUTPUT_CHANGED */
void output_sound_changed(void);

/* Write the own set global_settings holds, if it changed: at power-off,
 * which does not leave it */
void output_sound_save(void);

/* Before Reset Settings: the own set global_settings holds is kept and the
 * headphones' set put back unapplied, so the reset and config.cfg reach
 * the headphones' set. settings_apply() then follows the output again. */
void output_sound_reset(void);

/* The settings' callback */
void output_sound_choice_set(int choice);

/* Put the output's own set in global_settings for an Edit screen until
 * output_sound_edit_end(); whatever is playing hears it meanwhile */
void output_sound_edit_begin(enum output_sound_to to);
void output_sound_edit_end(void);

/* Debug > Pretend Output: act as though `to` were playing, while the sound
 * still goes where it goes; OUTPUT_TO_HEADPHONES ends it */
void output_sound_pretend(enum output_sound_to to);
enum output_sound_to output_sound_pretending(void);

/* The output playback is on, and the choice made for it */
enum output_sound_to output_sound_playing(void);
int output_sound_choice(enum output_sound_to to);

/* While an output's own set is in global_settings: where the headphones'
 * value of the listening setting stored at `var` is kept, for config.cfg.
 * NULL for any other setting, or while the headphones' set is live. */
const void *output_sound_headphones_value(const void *var);

/* Whether the setting stored at `var` is one an output's own set holds */
bool output_sound_is_listening(const void *var);

#endif /* OUTPUT_SOUND_H */

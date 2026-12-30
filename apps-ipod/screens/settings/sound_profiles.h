/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to sound_profiles.c.
 ****************************************************************************/

#ifndef _SOUND_PROFILES_H_
#define _SOUND_PROFILES_H_

#include <stdbool.h>

/* Sound Settings > Sound Profiles; MENU_ATTACHED_USB or 0 */
int sound_profiles_screen(void);
/* Loads the profile called `name` and makes it the current one, saying
 * nothing. False when it could not be read. UI thread. */
bool sound_profile_load_quiet(const char *name);

/* Now Playing's Next Sound Profile: loads the profile after the last one
 * loaded, wrapping round, and splashes its name. */
int sound_profile_next(void);

#endif /* _SOUND_PROFILES_H_ */

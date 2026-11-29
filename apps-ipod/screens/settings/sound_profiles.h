/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to sound_profiles.c.
 ****************************************************************************/

#ifndef _SOUND_PROFILES_H_
#define _SOUND_PROFILES_H_

/* Sound Settings > Sound Profiles; MENU_ATTACHED_USB or 0 */
int sound_profiles_screen(void);

/* Now Playing's Next Sound Profile: loads the profile after the last one
 * loaded, wrapping round, and splashes its name. */
int sound_profile_next(void);

#endif /* _SOUND_PROFILES_H_ */

/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * What a firmware reload shows: a card over the screen it was started from,
 * which the panel keeps until the new image draws, and a dialog when the file
 * will not load. Stands in for the firmware's plain text in rolo.c.
 ****************************************************************************/
#include "config.h"
#include "rolo.h"
#include "lang.h"
#include "widgets/splash.h"
#include "widgets/dialog_prose.h"

/* Drawn once, before the reload takes the whole buffer, and not spoken: the
 * voice's buffer is taken from under it. */
void rolo_show_stage(enum rolo_stage stage)
{
    if (stage == ROLO_LOADING)
        splash(0, str(LANG_RESTARTING));
}

void rolo_show_error(const char *text)
{
    dialog_prose_show(str(LANG_RESTART_FAILED), text);
}

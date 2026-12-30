/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The DSD Output screen (Debug): how the USB DAC connected now takes DSD,
 * and a choice of the other ways, for a DAC the rule gets wrong. Select on
 * a way restarts the DAC with it, so a DSD track playing is heard the new
 * way at once; Save keeps it for that DAC (dsd_out.c), and leaving without
 * saving goes back to the way saved. "The rule's way" with Save forgets the
 * DAC's saved way.
 *
 * Parts: the lines, the screen.
 ****************************************************************************/

#include <stdbool.h>
#include <string.h>
#include "config.h"
#include "kernel.h"
#include "usb.h"
#include "usb_drv.h"
#include "usb_host_audio.h"
#include "input/action.h"
#include "settings/settings.h"
#include "widgets/list.h"
#include "widgets/splash.h"
#include "audio/dsd_out.h"
#include "screens/system/dsd_output.h"

/* ---- The lines --------------------------------------------------------- */

static const char * const way_names[USB_DSD_MODES] = {
    [USB_DSD_DECODE]          = "Decode to PCM",
    [USB_DSD_DOP]             = "DoP",
    [USB_DSD_NATIVE]          = "Native",
    [USB_DSD_NATIVE_REVERSED] = "Native, bytes reversed",
    [USB_DSD_NATIVE_BITS]     = "Native, bits reversed",
    [USB_DSD_NATIVE_BOTH]     = "Native, both reversed",
};

/* The lines above the choices, a fixed count so that a choice's line does
 * not move as the DAC restarts */
#define INFO_LINES 6
/* The choices: the rule's way, each way, then Save */
#define CHOICE_RULE  INFO_LINES
#define CHOICE_FIRST (INFO_LINES + 1)
#define CHOICE_SAVE  (CHOICE_FIRST + USB_DSD_MODES)

static const char *way_name(int mode)
{
    return mode >= 0 && mode < USB_DSD_MODES ? way_names[mode] : "?";
}

static void add_lines(void)
{
    const struct usb_host_audio_status *a = usb_host_audio_get_status();
    int tried = dsd_out_tried();

    simplelist_reset_lines();
    simplelist_addline("Send DSD to DAC: %s",
                       global_settings.usb_dac_dsd ? "On" : "Off");
    simplelist_addline("DAC %04x:%04x %s", a->vid, a->pid,
                       usb_host_get_enum()->product);
    if (a->raw_alt)
        simplelist_addline("Raw DSD setting: IF%d.%d", a->iface, a->raw_alt);
    else
        simplelist_addline("Raw DSD setting: none");
    simplelist_addline("Rule: %s", way_name(a->dsd_rule));
    simplelist_addline("Now: %s%s", way_name(a->dsd_mode),
                       dsd_out_unsaved() ? " (not saved)" :
                       tried >= 0 ? " (saved)" : "");
    simplelist_addline("Sending: %s", a->sending == USB_DSD_DECODE ? "PCM" :
                       way_name(a->sending));

    simplelist_addline("%s The rule's way", tried < 0 ? "*" : " ");
    for (int m = 0; m < USB_DSD_MODES; m++)
        simplelist_addline("%s %s%s", tried == m ? "*" : " ", way_names[m],
                           a->dsd_can & (1u << m) ? "" : " (cannot)");
    simplelist_addline("  Save");
}

/* ---- The screen -------------------------------------------------------- */

static int dsd_output_callback(int btn, struct gui_synclist *lists)
{
    const struct usb_host_audio_status *a = usb_host_audio_get_status();

    if (btn == ACTION_STD_OK && usb_dac_playing())
    {
        int line = gui_synclist_get_sel_pos(lists);

        if (line == CHOICE_RULE)
            dsd_out_try(-1);
        else if (line >= CHOICE_FIRST && line < CHOICE_SAVE &&
                 (a->dsd_can & (1u << (line - CHOICE_FIRST))) &&
                 !dsd_out_try(line - CHOICE_FIRST))
            splash(HZ, "No room for another DAC");
        else if (line == CHOICE_SAVE)
            splash(HZ, dsd_out_save() ? "Saved" : "Could not save");
        btn = ACTION_REDRAW;
    }
    if (!usb_dac_playing())
    {
        simplelist_reset_lines();
        simplelist_addline("No USB DAC playing");
        simplelist_addline("Turn on USB DAC Output");
    }
    else
        add_lines();
    return btn == ACTION_NONE ? ACTION_REDRAW : btn;
}

bool dsd_output_screen(void)
{
    struct simplelist_info info;
    bool ret;

    simplelist_info_init(&info, "DSD Output", 0, NULL);
    info.action_callback = dsd_output_callback;
    info.scroll_all = true;
    info.timeout = HZ/2;
    /* The list sizes itself from the lines before it first calls back */
    dsd_output_callback(ACTION_REDRAW, NULL);
    ret = simplelist_show_list(&info);
    if (dsd_out_revert())
        splash(HZ, "Not saved");
    return ret;
}

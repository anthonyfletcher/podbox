/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * DSD to a USB DAC: which tracks go to the DAC as DSD, and each DAC's way
 * of taking it.
 *
 * A DSD track goes to the DAC as DSD when the USB DAC is playing, the Send
 * DSD to DAC setting is on and the DAC takes DSD at the track's mixer rate:
 * four times id3->frequency, which for DSD is the DSD rate / 64, so 176.4
 * kHz for DSD64 and 352.8 kHz for DSD128. Those rates are kept for DSD:
 * PCM never plays at one, since the sink sends whatever plays there as DSD.
 *
 * The sink chooses each DAC's way (native or DoP) by a rule; a DAC the rule
 * gets wrong has its way saved, by the DSD Output screen, in
 * library/user/usb_dacs.dat, which only the player writes. The table the
 * sink reads is the ways as tried, which the screen changes before it saves.
 *
 * The rest is elsewhere: the codec thread sends the codec's frames past the
 * DSP and tells the mixer they are DSD, the codec packs them, and the audio
 * thread restarts a DSD track whose output changes under it.
 *
 * Parts: tracks and rates, the saved ways, the screen's side.
 ****************************************************************************/
#include "config.h"

#ifdef HAVE_USB_HOST_AUDIO
#include <string.h>
#include "system.h"
#include "file.h"
#include "pcm.h"
#include "pcm_sink.h"
#include "usb.h"
#include "usb_host_audio.h"
#include "database/libfile.h"
#include "system/library_files.h"
#include "audio/dsd_out.h"

#define DSD_DACS_MAX 16

/* ---- Tracks and rates -------------------------------------------------- */

static bool on_usb_dac(void)
{
    return pcm_current_sink() == PCM_SINK_USB_HOST;
}

unsigned long dsd_out_rate(const struct mp3entry *id3)
{
    unsigned long rate;

    if (!id3 || id3->codectype != AFMT_DSD || !on_usb_dac())
        return 0;
    rate = id3->frequency * 4;
    return usb_host_audio_dsd_rate(rate) ? rate : 0;
}

bool dsd_out_reserved_rate(unsigned long rate)
{
    return on_usb_dac() && usb_host_audio_is_dsd_rate(rate);
}

/* The DAC's way is chosen at its start, so a change restarts a DAC that is
 * playing; its return makes the audio thread look again at the track
 * playing. */
static void restart_dac(void)
{
    if (usb_dac_playing())
        usb_host_stream(true);
}

/* ---- The saved ways ---------------------------------------------------- */

static struct usb_dsd_choice saved[DSD_DACS_MAX], tried[DSD_DACS_MAX];
static int saved_count, tried_count;
/* False while a file that could not be read must not be written over: one
 * from a later version, or one unread */
static bool may_save = true;

static void load_saved(void)
{
    struct libfile_header h;
    int fd = libfile_open(LIB_USB_DACS_FILE, LIB_USB_DACS_MAGIC,
                          LIB_USB_DACS_VERSION, sizeof(saved[0]), &h, NULL);

    saved_count = 0;
    if (fd >= 0)
    {
        int count = MIN((int)h.count, DSD_DACS_MAX);
        ssize_t want = count * (ssize_t)sizeof(saved[0]);

        if (read(fd, saved, want) == want)
            saved_count = count;
        close(fd);
    }
    else
        may_save = libfile_replaceable(LIB_USB_DACS_FILE, fd);
    memcpy(tried, saved, sizeof(tried));
    tried_count = saved_count;
    usb_host_audio_set_dsd_choices(tried, tried_count);
}

/* Where the DAC connected now is in table, count for nowhere */
static int dac_index(const struct usb_dsd_choice *table, int count)
{
    const struct usb_host_audio_status *a = usb_host_audio_get_status();
    int i;

    for (i = 0; i < count; i++)
        if (table[i].vid == a->vid && table[i].pid == a->pid)
            break;
    return i;
}

/* The way the DAC connected now has in table, -1 for none */
static int way_in(const struct usb_dsd_choice *table, int count)
{
    int i = dac_index(table, count);

    return i < count ? table[i].mode : -1;
}

void dsd_out_set_mode(int mode)
{
    static int last = -1;

    if (last < 0)
        load_saved();
    usb_host_audio_set_dsd(mode != 0);
    if (last >= 0 && mode != last)
        restart_dac();
    last = mode;
}

/* ---- The screen's side ------------------------------------------------- */

bool dsd_out_try(int mode)
{
    const struct usb_host_audio_status *a = usb_host_audio_get_status();
    int i = dac_index(tried, tried_count);
    if (mode < 0)
    {
        if (i < tried_count)
            tried[i] = tried[--tried_count];
    }
    else if (i == DSD_DACS_MAX)
        return false;
    else
    {
        memset(&tried[i], 0, sizeof(tried[i]));
        tried[i].vid = a->vid;
        tried[i].pid = a->pid;
        tried[i].mode = mode;
        if (i == tried_count)
            tried_count++;
    }
    usb_host_audio_set_dsd_choices(tried, tried_count);
    restart_dac();
    return true;
}

int dsd_out_tried(void)
{
    return way_in(tried, tried_count);
}

bool dsd_out_unsaved(void)
{
    return way_in(tried, tried_count) != way_in(saved, saved_count);
}

bool dsd_out_save(void)
{
    static struct libfile_writer w;     /* UI thread only; ~290 bytes */
    bool ok;

    if (!may_save)
        return false;
    ok = libfile_begin(&w, LIB_USB_DACS_FILE, LIB_USB_DACS_MAGIC,
                            LIB_USB_DACS_VERSION, sizeof(tried[0]), NULL);

    if (ok && tried_count)
        ok = libfile_write(&w, tried, tried_count * sizeof(tried[0]),
                           tried_count);
    if (!libfile_finish(&w, ok))
        return false;
    memcpy(saved, tried, sizeof(saved));
    saved_count = tried_count;
    return true;
}

bool dsd_out_revert(void)
{
    bool now = dsd_out_unsaved();
    bool any = tried_count != saved_count ||
               memcmp(tried, saved, tried_count * sizeof(tried[0]));

    memcpy(tried, saved, sizeof(tried));
    tried_count = saved_count;
    usb_host_audio_set_dsd_choices(tried, tried_count);
    if (now)
        restart_dac();
    return any;
}
#endif /* HAVE_USB_HOST_AUDIO */

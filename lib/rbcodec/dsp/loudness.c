/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Loudness Compensation. Below a reference volume the ear loses bass faster
 * than the middle (the equal-loudness contours, ISO 226:2003); this lifts
 * the bass by what was lost, on the audio DSP only.
 *
 * One first-order shelf a channel. A low shelf lifting the bass by B with
 * B cut overall is the high shelf at the same midpoint cutting by B, so the
 * stage never adds level and so never clips; the caller raises the analog
 * volume by the cut. The treble is left alone: a treble lift cuts the fit's
 * error by less than a third.
 *
 * Parts, in order:
 *   - the fitted lift
 *   - the stage
 ****************************************************************************/
#include "rbcodecconfig.h"
#include "platform.h"
#include "fixedpoint.h"
#include "dsp_proc_entry.h"
#include "dsp_filter.h"
#include "eq_filter.h"
#include "dsp_misc.h"
#include "loudness.h"

/** the fitted lift **/

/* First-order low shelf midpoint, and its gain in tenths of a dB by dB
 * under the reference: the closest fit to the contours' difference from
 * 80 phon, 40 Hz-12 kHz, capped at +12 dB (within 1 dB rms down to 30 dB
 * under). The cut a 1 dB step makes never exceeds 0.5 dB. */
#define LOUDNESS_BASS_HZ 210
#define LOUDNESS_UNDER_MAX 30   /* the lift is +12 dB from here down */

static const unsigned char lift[LOUDNESS_UNDER_MAX + 1] =
{
      0,   4,   8,  12,  16,  20,  24,  29,  33,  37,
     41,  45,  49,  53,  57,  61,  65,  69,  73,  77,
     81,  85,  89,  93,  97, 101, 105, 109, 113, 117,
    120,
};

/** the stage **/

static int loudness_gain;   /* tenths of a dB; 0 is off */
static struct dsp_filter loudness_filter IBSS_ATTR;

static void update_filter(unsigned int fout)
{
    eq_shelf1_coefs(false, fp_div(LOUDNESS_BASS_HZ, fout, 32),
                    -loudness_gain, 0, &loudness_filter);
}

int dsp_loudness_set(int under)
{
    int gain = lift[MAX(0, MIN(under, LOUDNESS_UNDER_MAX))];
    struct dsp_config *dsp = dsp_get_config(CODEC_IDX_AUDIO);

    if (gain == loudness_gain)
        return gain;
    loudness_gain = gain;

    if (gain)
        update_filter(dsp_get_output_frequency(dsp));
    dsp_proc_enable(dsp, DSP_PROC_LOUDNESS, gain != 0);
    if (gain && !dsp_proc_active(dsp, DSP_PROC_LOUDNESS))
    {
        filter_flush(&loudness_filter);
        dsp_proc_activate(dsp, DSP_PROC_LOUDNESS, true);
    }
    return gain;
}

static void loudness_process(struct dsp_proc_entry *this,
                             struct dsp_buffer **buf_p)
{
    struct dsp_buffer *buf = *buf_p;
    eq_high_shelf1_process((struct dsp_filter *)this->data, buf->p32,
                           buf->remcount, buf->format.num_channels);
}

static intptr_t loudness_configure(struct dsp_proc_entry *this,
                                   struct dsp_config *dsp,
                                   unsigned int setting,
                                   intptr_t value)
{
    switch (setting)
    {
    case DSP_PROC_INIT:
        if (value != 0)
            break;  /* Already enabled */
        this->data = (intptr_t)&loudness_filter;
        this->process = loudness_process;
        /* Fall-through */
    case DSP_FLUSH:
        filter_flush((struct dsp_filter *)this->data);
        break;

    case DSP_SET_OUT_FREQUENCY:
        update_filter(value);
        break;
    }

    return 0;
    (void)dsp;
}

DSP_PROC_DB_ENTRY(LOUDNESS,
                  loudness_configure);

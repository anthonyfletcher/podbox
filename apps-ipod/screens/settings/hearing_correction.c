/***************************************************************************
 * GNU General Public License (version 2+)
 * Hearing Correction: the kept hearing test, its filters at each strength,
 * and the file they live in. The filters are made on the background thread
 * the equaliser's fits use, so that eq_fit() never has two callers at
 * once; a kept test is fitted for all three strengths, the one set first,
 * and the file carries the filters, so a boot or a change of strength
 * plays them at once. Until a fit lands, what played before plays on. A
 * kept test reaches the file with its first fits.
 * The test is the listener's, one per player: taken with the headphone
 * correction folded into its tones, it describes the ears, whatever pair
 * they are listening through.
 * Parts, in order:
 *   - the file
 *   - making the filters, on the background thread
 *   - what the settings and the screens call
 ****************************************************************************/

#include "config.h"
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include "string-extra.h"
#include "system.h"
#include "kernel.h"
#include "file.h"
#include "rbpaths.h"
#include "settings/settings.h"
#include "system/strutil.h"
#include "system/bg_task.h"
#include "system/volume.h"
#include "eq_curve.h"
#include "eq_settings.h"
#include "hearing.h"
#include "hearing_fit.h"
#include "hearing_correction.h"
#include "eq_correction.h"
#include "sound.h"
#include "surround.h"
#include "afr.h"
#include "pbe.h"
#include "valve.h"

/* Rates the filters are made for; they hold within the DSP's limits at
 * both, as eq_fit() keeps them */
#define FIT_FS 44100

#define PRECUT_MAX  240     /* the Precut setting's range, tenths of a dB */
/* A level read from the file, tenths of a dB, is held within this of 0:
 * well past any the test plays, and short enough that the result's graph
 * finds its scale at once */
#define LEVEL_LIMIT 2000

struct fitted
{
    bool valid;
    int n[HEARING_EARS];
    struct eq_band_setting f[HEARING_EARS][HEARING_MAX_FILTERS];
    int precut;                 /* tenths of a dB */
};

static struct hearing_result result;
static bool have_result, file_read;
static struct fitted fits[HEARING_STRONG + 1];  /* by strength; 0 unused */
static volatile unsigned int result_gen;        /* moves when a test is kept */

/** the file **/

/* "key: n n n ...": up to max numbers after the colon */
static int numbers(const char *p, int *out, int max)
{
    int n = 0;

    p = strchr(p, ':');
    if (!p)
        return 0;
    p++;
    while (n < max)
    {
        char *end;
        long v;

        while (*p == ' ')
            p++;
        if (!*p)
            break;
        v = strtol(p, &end, 10);
        if (end == p)
            break;
        out[n++] = (int)v;
        p = end;
    }
    return n;
}

/* "fit S: nl [type hz q gain]... nr [...] precut". A line with a filter
 * the DSP cannot play as itself is passed over, and the strength fitted
 * again. UI thread, not re-entered. */
static void read_fit(const char *line)
{
    static int v[3 + 2 * 4 * HEARING_MAX_FILTERS];
    static struct fitted f;
    int k = 0, got;
    int s = atoi(line + 4);

    if (s < HEARING_LIGHT || s > HEARING_STRONG)
        return;
    got = numbers(line, v, ARRAYLEN(v));
    memset(&f, 0, sizeof f);
    for (int e = 0; e < HEARING_EARS; e++)
    {
        if (k >= got || v[k] < 0 || v[k] > HEARING_MAX_FILTERS)
            return;
        f.n[e] = v[k++];
        for (int i = 0; i < f.n[e]; i++, k += 4)
        {
            if (k + 4 > got)
                return;
            f.f[e][i].type = v[k];
            f.f[e][i].cutoff = v[k + 1];
            f.f[e][i].q = v[k + 2];
            f.f[e][i].gain = v[k + 3];
            if (!eq_band_valid(&f.f[e][i]))
                return;
        }
    }
    if (k >= got)
        return;
    f.precut = MAX(0, MIN(v[k], PRECUT_MAX));
    f.valid = true;
    fits[s] = f;
}

/* UI thread */
static void read_file(void)
{
    static char line[200];
    int fd, n, ears = 0;

    file_read = true;
    fd = open(HEARING_FILE, O_RDONLY);
    if (fd < 0)
        return;
    memset(&result, 0, sizeof result);
    while (read_line(fd, line, sizeof line) > 0)
    {
        if (!strncmp(line, "left:", 5))
            ears |= (numbers(line, result.thr[HEARING_LEFT], HEARING_TONES)
                     == HEARING_TONES) << HEARING_LEFT;
        else if (!strncmp(line, "right:", 6))
            ears |= (numbers(line, result.thr[HEARING_RIGHT], HEARING_TONES)
                     == HEARING_TONES) << HEARING_RIGHT;
        else if (!strncmp(line, "retest:", 7))
            numbers(line, result.retest, HEARING_EARS);
        else if (!strncmp(line, "date:", 5))
        {
            int d[3];
            if (numbers(line, d, 3) == 3)
            {
                result.year = d[0];
                result.month = d[1];
                result.day = d[2];
            }
        }
        else if (!strncmp(line, "correction:", 11))
        {
            const char *p = line + 11;
            while (*p == ' ')
                p++;
            strmemccpy(result.correction, p, sizeof result.correction);
        }
        else if (!strncmp(line, "fit ", 4))
            read_fit(line);
    }
    close(fd);
    for (int e = 0; e < HEARING_EARS; e++)
    {
        for (int k = 0; k < HEARING_TONES; k++)
            result.thr[e][k] = MAX(-LEVEL_LIMIT,
                                   MIN(result.thr[e][k], LEVEL_LIMIT));
        result.retest[e] = MAX(-LEVEL_LIMIT,
                               MIN(result.retest[e], LEVEL_LIMIT));
    }
    n = ears == 3;
    have_result = n;
    if (!have_result)
        memset(fits, 0, sizeof fits);
}

/* Part of a line, written whole or the file is given up. Background
 * thread. */
static bool put(int fd, const char *fmt, ...)
{
    static char buf[80];
    va_list ap;
    int len;

    va_start(ap, fmt);
    len = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    return len >= 0 && len < (int)sizeof buf
        && write(fd, buf, len) == len;
}

/* Written to a .part file renamed into place, so a failed write leaves the
 * test kept before. Background thread. */
static void write_file(const struct hearing_result *r)
{
    int fd = open(HEARING_FILE ".part", O_WRONLY | O_CREAT | O_TRUNC, 0666);
    bool ok;

    if (fd < 0)
        return;
    ok = put(fd, "# A hearing test: what each ear needed at 250 Hz to 8 kHz,"
                 " tenths of a dB\n")
        && put(fd, "date: %d %d %d\n", r->year, r->month, r->day)
        && put(fd, "correction: %s\n", r->correction);
    for (int e = 0; ok && e < HEARING_EARS; e++)
    {
        ok = put(fd, "%s:", e == HEARING_LEFT ? "left" : "right");
        for (int k = 0; ok && k < HEARING_TONES; k++)
            ok = put(fd, " %d", r->thr[e][k]);
        ok = ok && put(fd, "\n");
    }
    ok = ok && put(fd, "retest: %d %d\n", r->retest[0], r->retest[1]);
    for (int s = HEARING_LIGHT; ok && s <= HEARING_STRONG; s++)
    {
        const struct fitted *f = &fits[s];
        if (!f->valid)
            continue;
        ok = put(fd, "fit %d:", s);
        for (int e = 0; ok && e < HEARING_EARS; e++)
        {
            ok = put(fd, " %d", f->n[e]);
            for (int i = 0; ok && i < f->n[e]; i++)
                ok = put(fd, " %d %d %d %d", f->f[e][i].type,
                         f->f[e][i].cutoff, f->f[e][i].q, f->f[e][i].gain);
        }
        ok = ok && put(fd, " %d\n", f->precut);
    }
    if (close(fd) < 0)
        ok = false;
    if (!ok || rename(HEARING_FILE ".part", HEARING_FILE) < 0)
        remove(HEARING_FILE ".part");
}

/** making the filters, on the background thread **/

/* Unique on the thread, for bg_task_queued() */
#define HEARING_FIT_EVENT 6

static void fit_event(const struct queue_event *ev);
static struct bg_task fit_task = { .name = "Hearing fit",
                                   .handle_event = fit_event };
static bool started;
static unsigned int fitting_gen;

static int playing_precut;
static const struct fitted *live;   /* the filters playing, if any: play()'s
                                       copy */
static bool resting;                /* they play inside the EQ's fit */

/* The stage's own filters, or none while they rest: never yields */
static void post(void)
{
    if (live && !resting)
        dsp_hearing_set(live->f[HEARING_LEFT], live->n[HEARING_LEFT],
                        live->f[HEARING_RIGHT], live->n[HEARING_RIGHT],
                        live->precut);
    else
        dsp_hearing_set(NULL, 0, NULL, 0, 0);
}

/* The volume makes the precut up (volume.c), so it is asked again; resting
 * or not, the precut is the same */
static void play(int strength)
{
    /* A copy: a new test clears fits[] while these play on until its own
     * land, and the precut the volume makes up stays theirs */
    static struct fitted playing_set;
    const struct fitted *f = &fits[strength];

    live = NULL;
    if (strength != HEARING_OFF && have_result && f->valid)
    {
        playing_set = *f;
        live = &playing_set;
    }
    playing_precut = live ? live->precut : 0;
    post();
    loudness_update();
}

static bool fit_abort(void)
{
    return fitting_gen != result_gen || bg_task_should_stop(&fit_task);
}

/* One strength's filters; false if stopped */
static bool fit_strength(const struct hearing_result *r, int s)
{
    static int boost[HEARING_EARS][HEARING_TONES];
    static struct fitted f;
    int peak = 0;

    hearing_boost(r->thr, s, boost);
    memset(&f, 0, sizeof f);
    for (int e = 0; e < HEARING_EARS; e++)
    {
        int n = hearing_filters(boost[e], f.f[e], fit_abort);
        if (n < 0 || fit_abort())
            return false;
        f.n[e] = n;
        if (n > 0)
        {
            int p = eq_curve_peak(f.f[e], n, FIT_FS);
            if (p > peak)
                peak = p;
        }
    }
    /* Hundredths to tenths, up to the half dB */
    f.precut = (peak + 49) / 50 * 5;
    f.valid = true;
    fits[s] = f;
    return true;
}

static void fit_event(const struct queue_event *ev)
{
    static struct hearing_result r;
    (void)ev;
    fitting_gen = result_gen;
    if (!have_result)
        return;
    r = result;

    cpu_boost(true);
    for (int pass = 0; pass <= HEARING_STRONG; pass++)
    {
        /* The strength set first, then the rest */
        int s = pass == 0 ? global_settings.hearing_correction : pass;
        if (s == HEARING_OFF || fits[s].valid)
            continue;
        if (!fit_strength(&r, s))
            break;
        if (s == global_settings.hearing_correction)
        {
            play(s);
            eq_correction_hearing_landed();
        }
    }
    cpu_boost(false);
    /* The file is written here only, so that two writers never meet in it */
    if (fitting_gen == result_gen)
        write_file(&r);
}

static void post_fit(void)
{
    if (started && !bg_task_queued(&fit_task, HEARING_FIT_EVENT))
        bg_task_post(&fit_task, HEARING_FIT_EVENT);
}

/** what the settings and the screens call **/

const struct hearing_result *hearing_result(void)
{
    if (!file_read)
        read_file();
    return have_result ? &result : NULL;
}

void hearing_keep(const struct hearing_result *r)
{
    file_read = true;
    result = *r;
    have_result = true;
    result_gen++;
    memset(fits, 0, sizeof fits);
    if (global_settings.hearing_correction == HEARING_OFF)
        global_settings.hearing_correction = HEARING_MEDIUM;
    post_fit();
}

void hearing_apply(void)
{
    int s = global_settings.hearing_correction;

    if (!file_read)
        read_file();
    if (s != HEARING_OFF && have_result && !fits[s].valid)
    {
        post_fit();
        return;                 /* what plays, plays on until it lands */
    }
    play(s);
    eq_correction_refold();
}

void hearing_correction_set(int strength)
{
    (void)strength;             /* global_settings has it already */
    hearing_apply();
}

void hearing_start(void)
{
    started = true;
    hearing_apply();
}

int hearing_most_boost(const struct hearing_result *r, int strength,
                       int *ear, int *tone)
{
    int boost[HEARING_EARS][HEARING_TONES];
    int most = 0;

    *ear = HEARING_LEFT;
    *tone = 0;
    hearing_boost(r->thr, strength, boost);
    for (int e = 0; e < HEARING_EARS; e++)
        for (int k = 0; k < HEARING_TONES; k++)
            if (boost[e][k] > most)
            {
                most = boost[e][k];
                *ear = e;
                *tone = k;
            }
    return most;
}

int hearing_precut(void)
{
    return playing_precut;
}

int hearing_playing(struct eq_band_setting f[HEARING_EARS][HEARING_MAX_FILTERS],
                    int n[HEARING_EARS])
{
    if (!live)
        return 0;
    memcpy(f, live->f, sizeof live->f);
    n[HEARING_LEFT] = live->n[HEARING_LEFT];
    n[HEARING_RIGHT] = live->n[HEARING_RIGHT];
    return n[HEARING_LEFT] + n[HEARING_RIGHT];
}

void hearing_rest(bool rest)
{
    if (rest == resting)
        return;
    resting = rest;
    post();
}

bool hearing_resting(void)
{
    return resting && live;
}

/* The stages between the EQ and Hearing that mix the channels or are not
 * a plain filter: a fold puts each ear's correction before them */
bool hearing_fold_blocked(void)
{
    return global_settings.channel_config != SOUND_CHAN_STEREO
        || global_settings.surround_enabled
        || global_settings.afr_enabled
        || global_settings.pbe
        || global_settings.valve_amp != VALVE_OFF;
}

/* Those settings' own callbacks, then whether the fold still holds */
void hearing_channels_set(int value)
{
    sound_set_channels(value);
    eq_correction_refold();
}

void hearing_surround_set(int value)
{
    dsp_surround_enable(value);
    eq_correction_refold();
}

void hearing_afr_set(int value)
{
    dsp_afr_enable(value);
    eq_correction_refold();
}

void hearing_pbe_set(int value)
{
    dsp_pbe_enable(value);
    eq_correction_refold();
}

void hearing_valve_set(int value)
{
    dsp_valve_set_preset(value);
    eq_correction_refold();
}

bool hearing_varies(const struct hearing_result *r)
{
    /* The first 1 kHz is the third tone, after 250 and 500 Hz */
    for (int e = 0; e < HEARING_EARS; e++)
        if (abs(r->retest[e] - r->thr[e][2]) > 60)
            return true;
    return false;
}

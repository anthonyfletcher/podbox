/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Headphone Correction: a file of filters per pair of headphones, played
 * beside the owner's own EQ bands and never edited on the player. The
 * setting names the file; the equalizer gives its filters the DSP slots
 * past the settings' ten bands (eq_apply()).
 *
 * Two formats are read, told apart line by line: Equalizer APO's
 * ParametricEQ.txt, AutoEq's main output ("Filter 1: ON PK Fc 105 Hz Gain
 * -6.9 dB Q 0.37"), and the Rockbox .cfg autoeq.app exports ("eq peak
 * filter 3: 105, 4, -69"), with an owner's own saved preset's "eq filter N"
 * lines besides. Anything else in a file is passed over. Q is kept in
 * hundredths, as AutoEq writes it.
 *
 * Parts, in order:
 *   - reading a file
 *   - the chosen correction, as the DSP plays it
 *   - fitting the correction, the owner's bands and Virtual Speakers'
 *     peaks together, or with Fewer Filters the owner's bands alone; with
 *     Fewer Filters, Hearing Correction folded in, a fit per ear
 *   - the list
 ****************************************************************************/

#include "config.h"
#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include "string-extra.h"
#include "system.h"
#include "kernel.h"
#include "file.h"
#include "dir.h"
#include "lang.h"
#include "settings/settings.h"
#include "system/strutil.h"
#include "widgets/list.h"
#include "widgets/splash.h"
#include "root_menu.h"
#include "system/bg_task.h"
#include "system/debug_log.h"
#include "dsp_misc.h"
#include "crossfeed.h"
#include "vspeakers.h"
#include "pcm_sampr.h"
#include "eq_settings.h"
#include "eq_curve.h"
#include "eq_fit.h"
#include "eq_correction.h"
#include "hearing_fit.h"
#include "hearing_correction.h"

/** reading a file **/

struct corr_filter
{
    int type;       /* enum eq_filter_type */
    int fc;         /* Hz */
    int q100;       /* Q in hundredths */
    int g10;        /* gain in tenths of a dB */
};

enum corr_error
{
    CORR_OK = 0,
    CORR_UNREADABLE,        /* cannot be opened, or holds no filter */
    CORR_TOO_MANY,
    CORR_BAD_FILTER,        /* a filter of a type the EQ has not, or fc or
                             * Q out of its range */
};

/* fc from 20 Hz to 22040 Hz, Q from 0.1 to 64 */
static bool filter_in_range(const struct corr_filter *f)
{
    return f->fc >= EQ_CUTOFF_MIN && f->fc <= EQ_CUTOFF_MAX
        && f->q100 >= 10 && f->q100 <= 6400;
}

/* A decimal at s, scaled by 10^places and rounded half away from zero.
 * False if there is no number there. */
static bool parse_fixed(const char *s, int places, int *out)
{
    bool neg = false, digits = false;
    long v = 0;
    int scale = 0;

    while (*s == ' ')
        s++;
    if (*s == '-' || *s == '+')
        neg = *s++ == '-';
    for (; *s >= '0' && *s <= '9'; s++, digits = true)
        if ((v = v * 10 + (*s - '0')) > 1000000)
            return false;
    if (*s == '.')
    {
        for (s++; *s >= '0' && *s <= '9'; s++, digits = true)
        {
            if (scale < places)
            {
                v = v * 10 + (*s - '0');
                scale++;
            }
            else if (scale == places)
            {
                if (*s >= '5')
                    v++;
                scale++;
            }
        }
    }
    for (; scale < places; scale++)
        v *= 10;
    if (!digits)
        return false;
    *out = neg ? -v : v;
    return true;
}

/* "Filter 1: ON PK Fc 105 Hz Gain -6.9 dB Q 0.37". False for a filter the
 * EQ cannot play; *f->g10 is 0 for one that is off. */
static bool parse_apo(char *line, struct corr_filter *f)
{
    char *tok[12];
    int n = 0;
    char *p = strchr(line, ':');
    bool have_fc = false, have_q = false;

    if (!p)
        return false;
    for (char *save, *t = strtok_r(p + 1, " \t", &save);
         t && n < (int)ARRAYLEN(tok); t = strtok_r(NULL, " \t", &save))
        tok[n++] = t;
    if (n < 2)
        return false;
    f->g10 = 0;
    if (strcmp(tok[0], "ON"))
        return true;
    if (!strcmp(tok[1], "PK"))
        f->type = EQ_FILTER_PEAK;
    else if (!strcmp(tok[1], "LSC") || !strcmp(tok[1], "LS"))
        f->type = EQ_FILTER_LOW_SHELF;
    else if (!strcmp(tok[1], "HSC") || !strcmp(tok[1], "HS"))
        f->type = EQ_FILTER_HIGH_SHELF;
    else
        return false;
    for (int i = 2; i + 1 < n; i++)
    {
        if (!strcmp(tok[i], "Fc"))
            have_fc = parse_fixed(tok[i + 1], 0, &f->fc);
        else if (!strcmp(tok[i], "Gain")
                 && !parse_fixed(tok[i + 1], 1, &f->g10))
            return false;
        else if (!strcmp(tok[i], "Q"))
            have_q = parse_fixed(tok[i + 1], 2, &f->q100);
    }
    if (!have_q)
    {
        if (f->type == EQ_FILTER_PEAK)
            return false;
        f->q100 = 71;
    }
    return have_fc && filter_in_range(f);
}

/* "eq peak filter 3: 105, 4, -69" or "eq filter 3: 105, 4, -69, PEAK",
 * Q and gain in tenths. -1 if the line is no filter, else as parse_apo(). */
static int parse_cfg(char *line, struct corr_filter *f)
{
    char *name, *value, *field[4];
    int n = 0, q10;

    if (!settings_parseline(line, &name, &value))
        return -1;
    if (!strcmp(name, "eq low shelf filter"))
        f->type = EQ_FILTER_LOW_SHELF;
    else if (!strcmp(name, "eq high shelf filter"))
        f->type = EQ_FILTER_HIGH_SHELF;
    else if (!strncmp(name, "eq peak filter ", 15))
        f->type = EQ_FILTER_PEAK;
    else if (!strncmp(name, "eq filter ", 10))
        f->type = -1;
    else
        return -1;
    for (char *save, *t = strtok_r(value, ",", &save);
         t && n < (int)ARRAYLEN(field); t = strtok_r(NULL, ",", &save))
        field[n++] = t;
    if (n < 3 || !parse_fixed(field[0], 0, &f->fc)
        || !parse_fixed(field[1], 0, &q10)
        || !parse_fixed(field[2], 0, &f->g10))
        return 0;
    if (f->type < 0)
    {
        const char *t = n > 3 ? field[3] : "PEAK";
        while (*t == ' ')
            t++;
        if (!strcmp(t, "LOW_SHELF"))
            f->type = EQ_FILTER_LOW_SHELF;
        else if (!strcmp(t, "HIGH_SHELF"))
            f->type = EQ_FILTER_HIGH_SHELF;
        else
            f->type = EQ_FILTER_PEAK;
    }
    f->q100 = q10 * 10;
    return filter_in_range(f);
}

static enum corr_error read_correction(const char *file,
                                       struct corr_filter *f, int *count)
{
    static char path[MAX_PATH], line[128];  /* UI thread only */
    enum corr_error err = CORR_OK;
    int fd, n = 0;
    bool first = true;

    *count = 0;
    snprintf(path, sizeof path, EQ_CORRECTION_DIR "/%s", file);
    fd = open(path, O_RDONLY);
    if (fd < 0)
        return CORR_UNREADABLE;
    while (err == CORR_OK && read_line(fd, line, sizeof line) > 0)
    {
        struct corr_filter t;
        char *p = line;
        int ok;

        /* A byte-order mark, which a Windows editor adds without saying so */
        if (first)
        {
            first = false;
            if (!strncmp(p, BOM_UTF_8, BOM_UTF_8_SIZE))
                p += BOM_UTF_8_SIZE;
        }
        if (!strncmp(p, "Filter", 6))
            ok = parse_apo(p, &t);
        else if ((ok = parse_cfg(p, &t)) < 0)
            continue;
        if (!ok)
            err = CORR_BAD_FILTER;
        else if (t.g10 == 0)
            continue;               /* off, or flat: no filter */
        else if (n == EQ_CORRECTION_MAX)
            err = CORR_TOO_MANY;
        else
        {
            if (t.g10 > EQ_GAIN_MAX)
                t.g10 = EQ_GAIN_MAX;
            if (t.g10 < EQ_GAIN_MIN)
                t.g10 = EQ_GAIN_MIN;
            f[n++] = t;
        }
    }
    close(fd);
    if (err == CORR_OK && n == 0)
        err = CORR_UNREADABLE;
    *count = err == CORR_OK ? n : 0;
    return err;
}

/** the chosen correction, as the DSP plays it **/

static struct
{
    bool loaded;
    char file[sizeof global_settings.eq_correction];
    struct corr_filter f[EQ_CORRECTION_MAX];
    int n;
} chosen;

static bool fits_both_rates(const struct eq_band_setting *s)
{
    return eq_band_fits(s, PLAY_SAMPR_MIN) && eq_band_fits(s, PLAY_SAMPR_MAX);
}

/* A file's filters as the DSP plays them: Q in tenths, and AutoEq's widest
 * filters, which can overflow the DSP as written, at the narrowest Q that
 * does not */
static void to_dsp(const struct corr_filter *f, int n,
                   struct eq_band_setting *out)
{
    for (int i = 0; i < n; i++)
    {
        struct eq_band_setting *s = &out[i];
        s->type = f[i].type;
        s->cutoff = f[i].fc;
        s->q = MAX(EQ_Q_MIN, (f[i].q100 + 5) / 10);
        s->gain = f[i].g10;
        while (s->q < EQ_Q_MAX && !fits_both_rates(s))
            s->q++;
        if (!fits_both_rates(s))
            s->gain = 0;
    }
}

int eq_correction_bands(struct eq_band_setting *out)
{
    const char *file = (const char *)global_settings.eq_correction;

    if (!file[0])
        return 0;
    /* An unusable file is kept as none, so the background thread, which
     * reaches here through eq_play_exact(), never reads it */
    if (!chosen.loaded || strcmp(chosen.file, file))
    {
        strmemccpy(chosen.file, file, sizeof chosen.file);
        read_correction(file, chosen.f, &chosen.n);
        chosen.loaded = true;
    }
    to_dsp(chosen.f, chosen.n, out);
    return chosen.n;
}

void eq_correction_forget(void)
{
    static struct eq_band_setting scratch[EQ_CORRECTION_MAX];

    chosen.loaded = false;
    eq_correction_bands(scratch);
}

const char *eq_correction_name(char *buf, size_t len)
{
    const char *file = (const char *)global_settings.eq_correction;
    int stem = strlen(file) - 4;

    if (!file[0] || !chosen.loaded || strcmp(chosen.file, file)
        || chosen.n == 0 || stem <= 0)
        return NULL;
    snprintf(buf, len, "%.*s", stem, file);
    return buf;
}

/** fitting the correction, the owner's bands and Virtual Speakers' peaks
 ** together **/

/* With a correction chosen, or with Fewer Filters on, the background
 * thread fits the correction and the owner's bands, a second after the last
 * change, in as few bands as stay within the fit's tolerance, and again
 * with Virtual Speakers' two peaks when it is on, kept if that saves on the
 * peaks' own pass. A fit that saves a filter plays in place of the exact
 * set; else, past ten bands, If Too Many Bands decides. The last FITS_KEPT
 * fits are kept, in RAM and in FITS_FILE, so a combination heard before
 * plays its fit at once, boot included. A change
 * plays the exact set at once where the caller is auditioning
 * (eq_audition()); elsewhere the fit playing plays on, if there is one.
 * While a fit is made, that fit, or else the half of the exact set that
 * changed, plays: the exact set is the heaviest the DSP gets, and a fit
 * made under it has what is left of the CPU, minutes on the 5G. A fit past
 * FIT_TIME_MAX is given up.
 * With Fewer Filters and Hearing Correction on, and nothing between the EQ
 * and Hearing that mixes the channels (hearing_fold_blocked()), each ear is
 * fitted again with its hearing filters. Where both fit and cost no more
 * than the two stages apart, the EQ plays a set per ear (its split mode)
 * and the Hearing stage rests: folded. Its precut and the volume's make-up
 * of it carry on, so the fold is no louder or quieter. */

/* Unique on the thread, for bg_task_queued() (art_cache.c has 3 and 4) */
#define FIT_EVENT 5

#define FITS_KEPT 8
#define FITS_FILE ROCKBOX_DIR "/eq_fits.dat"
/* Change it when the layout below or what eq_fit() makes of a job changes */
#define FITS_MAGIC 0x45514633   /* EQF3 */

static void fit_event(const struct queue_event *ev);
static struct bg_task fit_task = { .name = "EQ fit",
                                   .handle_event = fit_event };

struct fit_job
{
    struct eq_fit_band in[EQ_DSP_SLOTS];
    int n;                      /* 0 and no fold: nothing to fit */
    int nv;                     /* of them, Virtual Speakers' peaks, last */
    unsigned int fs;
    bool fold;                  /* Hearing's filters too, a fit per ear */
    int nh[HEARING_EARS];
    struct eq_fit_band hear[HEARING_EARS][HEARING_MAX_FILTERS];
};

struct kept_fit
{
    struct fit_job job;         /* job_empty(): an empty slot */
    int count;                  /* bands in out; EQ_FIT_NONE for none */
    bool vs_in;                 /* out carries Virtual Speakers' peaks */
    unsigned long used;         /* for replacing the least recent */
    struct eq_band_setting out[EQ_NUM_BANDS];
    bool folds;                 /* the fit per ear, fk and fout, plays */
    int fk[HEARING_EARS];
    struct eq_band_setting fout[HEARING_EARS][EQ_NUM_BANDS];
};

static struct fit_job want;     /* written on the UI thread */
static volatile unsigned int fit_gen;   /* moves whenever want does */
static volatile unsigned int fit_running;
static bool fit_started;        /* the background thread is up */
static bool fit_live;           /* the DSP plays a fit, Correction Only or
                                   the stand-in */
static bool standin;            /* the half of the exact set playing while a
                                   fit is made */
static bool standin_owner;      /* that half the owner's bands: they are
                                   what changed */

static struct kept_fit kept[FITS_KEPT];
static const struct kept_fit *playing;  /* the fit fit_live plays, if any */
static bool folded;             /* it plays a set per ear, Hearing resting */
static unsigned long kept_clock;
static bool kept_read;

/* For the Background Tasks screen */
static struct eq_fit_status status;

static bool job_empty(const struct fit_job *j)
{
    return j->n == 0 && !j->fold;
}

/* The same bands, Hearing's aside */
static bool same_base(const struct fit_job *a, const struct fit_job *b)
{
    return a->n == b->n && a->nv == b->nv && a->fs == b->fs
        && !memcmp(a->in, b->in, a->n * sizeof a->in[0]);
}

static bool same_hear(const struct fit_job *a, const struct fit_job *b)
{
    if (a->fold != b->fold)
        return false;
    for (int e = 0; a->fold && e < HEARING_EARS; e++)
        if (a->nh[e] != b->nh[e]
            || memcmp(a->hear[e], b->hear[e], a->nh[e] * sizeof a->hear[e][0]))
            return false;
    return true;
}

/* Whether a fit for a job asked with or without the fold plays folded */
static bool plays_folded(const struct kept_fit *f, bool fold)
{
    return fold && f->job.fold && f->folds;
}

/* Whether a fit can play on for a job: Virtual Speakers leaves out only
 * the peaks the fit carries, and they must be the job's */
static bool same_peaks(const struct kept_fit *f, const struct fit_job *job)
{
    if (!f->vs_in)
        return true;
    return f->job.nv == job->nv
        && !memcmp(&f->job.in[f->job.n - f->job.nv],
                   &job->in[job->n - job->nv], job->nv * sizeof job->in[0]);
}

/* A job's band within what eq_correction_fit() asks: a correction's Q
 * reaches 64 */
static bool in_sound(const struct eq_fit_band *b, int n)
{
    for (int i = 0; i < n; i++)
        if ((unsigned)b[i].type > EQ_FILTER_HIGH_SHELF
            || b[i].cutoff < EQ_CUTOFF_MIN || b[i].cutoff > EQ_CUTOFF_MAX
            || b[i].q100 < 10 || b[i].q100 > 6400
            || b[i].gain < EQ_GAIN_MIN || b[i].gain > EQ_GAIN_MAX)
            return false;
    return true;
}

static bool out_sound(const struct eq_band_setting *s, int n)
{
    for (int i = 0; i < n; i++)
        if (!eq_band_valid(&s[i]))
            return false;
    return true;
}

/* A file from a damaged write or another build: whatever does not hold
 * together is an empty slot */
static bool kept_sound(const struct kept_fit *f)
{
    for (int e = 0; e < HEARING_EARS; e++)
        if (f->job.nh[e] < 0 || f->job.nh[e] > HEARING_MAX_FILTERS
            || f->fk[e] < 0 || f->fk[e] > EQ_NUM_BANDS
            || !in_sound(f->job.hear[e], f->job.nh[e])
            || !out_sound(f->fout[e], f->fk[e]))
            return false;
    return f->job.n >= 0 && f->job.n <= EQ_DSP_SLOTS && f->job.nv >= 0
        && f->job.nv <= f->job.n && f->job.nv <= VSPEAKERS_PEAKS
        && f->count <= EQ_NUM_BANDS
        && f->count >= EQ_FIT_NONE
        && in_sound(f->job.in, f->job.n)
        && out_sound(f->out, f->count);
}

static void kept_load(void)
{
    uint32_t head[2];
    int fd;

    kept_read = true;
    fd = open(FITS_FILE, O_RDONLY);
    if (fd < 0)
        return;
    if (read(fd, head, sizeof head) != (ssize_t)sizeof head
        || head[0] != FITS_MAGIC
        || head[1] != sizeof kept
        || read(fd, kept, sizeof kept) != (ssize_t)sizeof kept)
        memset(kept, 0, sizeof kept);
    close(fd);
    for (int i = 0; i < FITS_KEPT; i++)
    {
        if (!kept_sound(&kept[i]))
            memset(&kept[i], 0, sizeof kept[i]);
        if (kept[i].used > kept_clock)
            kept_clock = kept[i].used;
    }
}

/* On the background thread. A file that cannot be written leaves the fits
 * in RAM for this session. */
static void kept_save(void)
{
    uint32_t head[2] = { FITS_MAGIC, sizeof kept };
    int fd = open(FITS_FILE, O_WRONLY | O_CREAT | O_TRUNC, 0666);

    if (fd < 0)
        return;
    if (write(fd, head, sizeof head) != (ssize_t)sizeof head
        || write(fd, kept, sizeof kept) != (ssize_t)sizeof kept)
    {
        close(fd);
        remove(FITS_FILE);
        return;
    }
    close(fd);
}

/* A fit for the job: with the fold asked, one made with the same hearing
 * filters; without, any of the same bands */
static struct kept_fit *kept_find(const struct fit_job *job)
{
    for (int i = 0; i < FITS_KEPT; i++)
        if (!job_empty(&kept[i].job) && same_base(&kept[i].job, job)
            && (!job->fold || same_hear(&kept[i].job, job)))
        {
            kept[i].used = ++kept_clock;
            return &kept[i];
        }
    return NULL;
}

/* A fit of the job's bands, whatever its hearing filters */
static struct kept_fit *kept_find_base(const struct fit_job *job)
{
    struct fit_job bare = *job;

    bare.fold = false;
    return kept_find(&bare);
}

/* The slot for a new fit: an empty one, else the least recent not playing */
static struct kept_fit *kept_slot(void)
{
    struct kept_fit *k = NULL;

    for (int i = 0; i < FITS_KEPT; i++)
    {
        if (&kept[i] == playing)
            continue;
        if (job_empty(&kept[i].job))
            return &kept[i];
        if (!k || kept[i].used < k->used)
            k = &kept[i];
    }
    return k;
}

/* The fit can stand up to 0.5 dB above what Auto Headroom made room for.
 * Virtual Speakers' own gains make room for its peaks, so they are taken
 * back out here: a peak with its gain negated is its inverse. */
static void fit_precut(const struct kept_fit *f)
{
    static struct eq_band_setting all[EQ_NUM_BANDS + VSPEAKERS_PEAKS];
    int m = f->count;

    if (!global_settings.eq_auto_headroom)
        return;
    memcpy(all, f->out, m * sizeof all[0]);
    if (f->vs_in)
        for (int i = f->job.n - f->job.nv; i < f->job.n; i++)
            all[m++] = (struct eq_band_setting){
                f->job.in[i].type, f->job.in[i].cutoff,
                f->job.in[i].q100 / 10, -f->job.in[i].gain };
    int precut = eq_curve_headroom(eq_curve_peak(all, m, f->job.fs));
    dsp_set_eq_precut(MAX(precut, (int)global_settings.eq_precut));
}

/* The EQ's own precut and Hearing's, which rests: the volume makes up
 * Hearing's share as before. Auto Headroom asks no less than either ear's
 * fit needs. */
static void fold_precut(const struct kept_fit *f)
{
    static struct eq_band_setting all[EQ_NUM_BANDS + VSPEAKERS_PEAKS];
    int precut = global_settings.eq_precut + hearing_precut();

    for (int e = 0; global_settings.eq_auto_headroom && e < HEARING_EARS; e++)
    {
        int m = f->fk[e];
        memcpy(all, f->fout[e], m * sizeof all[0]);
        for (int i = f->job.n - f->job.nv; i < f->job.n; i++)
            all[m++] = (struct eq_band_setting){
                f->job.in[i].type, f->job.in[i].cutoff,
                f->job.in[i].q100 / 10, -f->job.in[i].gain };
        precut = MAX(precut,
                     eq_curve_headroom(eq_curve_peak(all, m, f->job.fs)));
    }
    dsp_set_eq_precut(precut);
}

/* Back to one set for both ears, and Hearing's own stage. Never yields. */
static void unfold(void)
{
    if (!folded)
        return;
    folded = false;
    dsp_set_eq_split(false);
    hearing_rest(false);
}

/* A set per ear in the EQ's slots, the left ear's first; Virtual Speakers'
 * peaks are in every ear's fit. Does not yield, so it lands whole. */
static void play_fold(const struct kept_fit *f)
{
    static const struct eq_band_setting flat = { EQ_FILTER_PEAK, 1000, 10, 0 };

    hearing_rest(true);
    if (f->job.nv)
        dsp_vspeakers_peaks_in_eq(true);
    for (int i = 0; i < EQ_DSP_SLOTS; i++)
    {
        int e = i / EQ_NUM_BANDS, j = i % EQ_NUM_BANDS;
        dsp_set_eq_coefs(i, j < f->fk[e] ? &f->fout[e][j] : &flat);
    }
    dsp_set_eq_split(true);
    if (!f->job.nv)
        dsp_vspeakers_peaks_in_eq(false);
    folded = true;
    fold_precut(f);
    playing = f;
    fit_live = true;
    standin = false;
}

/* One half of the exact set, the other flat: the owner's bands alone, or
 * the correction alone. Correction Only, and the stand-in while a fit is
 * made. The precut makes room for the half, Auto Headroom having seen the
 * whole. */
static void play_part(bool owner)
{
    static const struct eq_band_setting flat = { EQ_FILTER_PEAK, 1000, 10, 0 };
    static struct eq_band_setting part[EQ_DSP_SLOTS];
    int n;

    for (int i = 0; i < EQ_DSP_SLOTS; i++)
        part[i] = flat;
    if (owner)
    {
        n = EQ_NUM_BANDS;
        for (int i = 0; i < n; i++)
        {
            part[i] = global_settings.eq_band_settings[i];
            if (!eq_band_fits(&part[i], PLAY_SAMPR_MIN)
                || !eq_band_fits(&part[i], PLAY_SAMPR_MAX))
                part[i].gain = 0;
        }
    }
    else
        n = EQ_NUM_BANDS + eq_correction_bands(&part[EQ_NUM_BANDS]);
    for (int i = 0; i < EQ_DSP_SLOTS; i++)
        dsp_set_eq_coefs(i, &part[i]);
    dsp_vspeakers_peaks_in_eq(false);
    unfold();
    if (global_settings.eq_auto_headroom)
        dsp_set_eq_precut(MAX(eq_curve_headroom(eq_curve_peak(part, n,
                                  eq_dsp_frequency())),
                              (int)global_settings.eq_precut));
    playing = NULL;
    fit_live = true;
}

/* What plays once the fit is known: its fit per ear where the job asks the
 * fold, else it, or Correction Only where there are more bands than slots.
 * False when none: the exact set is the caller's to play. Does not yield,
 * so it lands whole. */
static bool play_fit(const struct kept_fit *f, bool fold)
{
    static const struct eq_band_setting flat = { EQ_FILTER_PEAK, 1000, 10, 0 };

    if (plays_folded(f, fold))
    {
        play_fold(f);
        return true;
    }
    if (f->count > 0)
    {
        /* Virtual Speakers drops its peaks first: for a moment neither
         * plays them, rather than both */
        if (f->vs_in)
            dsp_vspeakers_peaks_in_eq(true);
        for (int i = 0; i < EQ_DSP_SLOTS; i++)
            dsp_set_eq_coefs(i, i < f->count ? &f->out[i] : &flat);
        if (!f->vs_in)
            dsp_vspeakers_peaks_in_eq(false);
        unfold();
        fit_precut(f);
        playing = f;
        fit_live = true;
        standin = false;
        return true;
    }
    if (f->job.n - f->job.nv > EQ_NUM_BANDS
        && global_settings.eq_correction_overflow == EQ_OVERFLOW_CORRECTION)
    {
        play_part(false);
        standin = false;
        return true;
    }
    return false;
}

static bool fold_wanted(void)
{
    return global_settings.eq_fewer_filters && global_settings.eq_enabled
        && global_settings.hearing_correction != HEARING_OFF
        && !hearing_fold_blocked();
}

/* Hearing's filters as they play now into the job, an ear each. How many
 * in all, or -1 where an ear would bring the bands past what eq_fit()
 * takes. Not re-entered: neither thread yields in here. */
static int hearing_inputs(struct fit_job *job)
{
    static struct eq_band_setting f[HEARING_EARS][HEARING_MAX_FILTERS];
    int n[HEARING_EARS] = { 0, 0 };
    int all = hearing_playing(f, n);

    memset(job->hear, 0, sizeof job->hear);
    job->nh[HEARING_LEFT] = job->nh[HEARING_RIGHT] = 0;
    for (int e = 0; e < HEARING_EARS; e++)
        if (job->n + n[e] > EQ_DSP_SLOTS)
            return -1;
    for (int e = 0; all && e < HEARING_EARS; e++)
    {
        for (int i = 0; i < n[e]; i++)
            job->hear[e][i] = (struct eq_fit_band){
                f[e][i].type, f[e][i].cutoff, f[e][i].q * 10, f[e][i].gain };
        job->nh[e] = n[e];
    }
    return all;
}

bool eq_correction_fit(const struct eq_band_setting *owner, int nc, bool keep)
{
    static struct eq_band_setting last_owner[EQ_NUM_BANDS];
    static char last_file[sizeof global_settings.eq_correction];
    const char *file = (const char *)global_settings.eq_correction;
    bool was_live = fit_live;
    struct kept_fit *f;

    /* While a fit is made, the half that changed plays on; with no
     * correction, the owner's bands are the whole */
    standin_owner = nc == 0 || (memcmp(owner, last_owner, sizeof last_owner)
                                && !strcmp(file, last_file));
    memcpy(last_owner, owner, sizeof last_owner);
    strmemccpy(last_file, file, sizeof last_file);

    fit_live = false;
    standin = false;
    fit_gen++;
    want.n = 0;
    want.nv = 0;
    want.fold = false;
    if ((nc == 0 && !global_settings.eq_fewer_filters)
        || !global_settings.eq_enabled)
        return false;           /* the owner's bands alone play exactly */

    want.fs = eq_dsp_frequency();
    /* A band the exact set plays flat (apply_band()) is no band here */
    for (int i = 0; i < EQ_NUM_BANDS; i++)
        if (owner[i].gain != 0 && fits_both_rates(&owner[i]))
            want.in[want.n++] = (struct eq_fit_band){
                owner[i].type, owner[i].cutoff, owner[i].q * 10,
                owner[i].gain };
    if (nc == 0 && want.n < 2 && !fold_wanted())
    {
        want.n = 0;             /* one band cannot be fewer */
        return false;
    }
    for (int i = 0; i < nc; i++)
        want.in[want.n++] = (struct eq_fit_band){
            chosen.f[i].type, chosen.f[i].fc, chosen.f[i].q100,
            chosen.f[i].g10 };
    if (global_settings.crossfeed == CROSSFEED_TYPE_VIRTUAL
        && want.n + VSPEAKERS_PEAKS <= EQ_DSP_SLOTS)
    {
        struct eq_band_setting vs[VSPEAKERS_PEAKS];
        want.nv = vspeakers_peaks(vs);
        for (int i = 0; i < want.nv; i++)
            want.in[want.n++] = (struct eq_fit_band){
                vs[i].type, vs[i].cutoff, vs[i].q * 10, vs[i].gain };
    }

    /* Hearing's filters, if any play yet: the background thread asks
     * again, so one that lands later is folded in then */
    want.fold = fold_wanted() && hearing_result() && hearing_inputs(&want) >= 0;

    if (!kept_read)
        kept_load();
    f = kept_find(&want);
    if (f)
        return play_fit(f, want.fold);
    if (fit_started && !bg_task_queued(&fit_task, FIT_EVENT))
        bg_task_post(&fit_task, FIT_EVENT);
    if (keep && was_live && playing && same_peaks(playing, &want))
    {
        /* A fold of other hearing filters, or none asked: the fit without
         * it until the new one lands, Hearing playing its own */
        if (folded && !(want.fold && same_hear(&playing->job, &want)))
            return play_fit(playing, false);
        fit_live = true;        /* until the new one lands */
        if (folded)
            fold_precut(playing);
        else
            fit_precut(playing);
        return true;
    }
    return false;
}

int eq_correction_running(void)
{
    int n = 0;

    if (fit_live && playing)
        return folded ? MAX(playing->fk[0], playing->fk[1]) : playing->count;
    if (!fit_live)
        for (int i = 0; i < EQ_NUM_BANDS; i++)
            if (global_settings.eq_band_settings[i].gain)
                n++;
    return n + (global_settings.eq_correction[0] ? chosen.n : 0);
}

bool eq_correction_unfit(void)
{
    bool was = fit_live;
    fit_live = false;
    standin = false;
    fit_gen++;                  /* and stop a fit under way */
    want.n = 0;                 /* until eq_apply() asks again */
    want.fold = false;
    return was;
}

void eq_correction_start(void)
{
    fit_started = true;
    if (!job_empty(&want) && !bg_task_queued(&fit_task, FIT_EVENT))
        bg_task_post(&fit_task, FIT_EVENT);
}

bool eq_correction_folded(void)
{
    return folded;
}

void eq_correction_unfold(void)
{
    unfold();
}

void eq_correction_refold(void)
{
    if (folded || fold_wanted())
        eq_apply();
}

void eq_correction_hearing_landed(void)
{
    if (fit_started && want.fold && !bg_task_queued(&fit_task, FIT_EVENT))
        bg_task_post(&fit_task, FIT_EVENT);
}

void eq_correction_status(struct eq_fit_status *s)
{
    if (!kept_read)
        kept_load();
    *s = status;
    s->kept = 0;
    for (int i = 0; i < FITS_KEPT; i++)
        if (!job_empty(&kept[i].job))
            s->kept++;
}

/* On the background thread: nothing left to stand in for */
static void play_whole(void)
{
    fit_live = false;
    standin = false;
    eq_play_exact();
}

/* On the background thread: the fit made for what plays now */
static void land(const struct kept_fit *f, bool fold)
{
    if (!play_fit(f, fold) && fit_live)
        play_whole();
}

/* Past this a fit is given up, and If Too Many Bands decides */
#define FIT_TIME_MAX (60 * HZ)
static bool fit_overtime;

static bool fit_abort(void)
{
    if (current_tick - status.since > FIT_TIME_MAX)
        fit_overtime = true;
    return fit_overtime || fit_running != fit_gen
        || bg_task_should_stop(&fit_task);
}

/* Each ear's fit of the job's bands with its own hearing filters, at most
 * ten. 1 where both fit and the fold costs no more than the EQ and Hearing
 * apart, in filters run on one channel: an EQ band or one of Virtual
 * Speakers' peaks is two, a hearing filter one. 0 where not, and
 * EQ_FIT_ABORTED if stopped. */
static int fold_fit(const struct fit_job *job, int k, bool vs_in,
                    int fk[HEARING_EARS],
                    struct eq_band_setting fout[HEARING_EARS][EQ_NUM_BANDS])
{
    static struct eq_fit_band in[EQ_DSP_SLOTS];
    int ne = job->n - job->nv;
    int apart = 2 * (k > 0 ? k : ne) + job->nh[HEARING_LEFT]
                + job->nh[HEARING_RIGHT] + (vs_in ? 0 : 2 * job->nv);

    for (int e = 0; e < HEARING_EARS; e++)
    {
        int n = job->n + job->nh[e];

        if (e > 0 && job->nh[e] == job->nh[0]
            && !memcmp(job->hear[e], job->hear[0],
                       job->nh[e] * sizeof job->hear[e][0]))
        {
            fk[e] = fk[0];      /* the ears alike */
            memcpy(fout[e], fout[0], sizeof fout[e]);
            continue;
        }
        if (n == 0)
        {
            fk[e] = 0;          /* nothing for this ear */
            continue;
        }
        memcpy(in, job->in, job->n * sizeof in[0]);
        memcpy(&in[job->n], job->hear[e], job->nh[e] * sizeof in[0]);
        fk[e] = eq_fit(in, n, EQ_NUM_BANDS, job->fs, fout[e], fit_abort);
        if (fk[e] == EQ_FIT_ABORTED)
            return EQ_FIT_ABORTED;
        if (fk[e] == EQ_FIT_NONE)
            return 0;
    }
    return fk[HEARING_LEFT] + fk[HEARING_RIGHT] <= apart;
}

/* On the background thread */
static void fit_event(const struct queue_event *ev)
{
    static struct fit_job job;
    static struct eq_band_setting out[EQ_NUM_BANDS], both[EQ_NUM_BANDS];
    static struct eq_band_setting fout[HEARING_EARS][EQ_NUM_BANDS];
    static struct kept_fit lost;
    struct kept_fit *f;
    const struct kept_fit *base = NULL;
    int k, ne, fk[HEARING_EARS] = { 0, 0 };
    bool vs_in = false, given_up = false, folds = false;
    long began;

    (void)ev;
    status.phase = EQ_FIT_SETTLING;
    do                          /* a second with nothing new */
    {
        fit_running = fit_gen;
        sleep(HZ);
    } while (fit_running != fit_gen);
    job = want;
    /* Hearing's filters as they play now: its fits land on this thread */
    if (job.fold)
        job.fold = hearing_inputs(&job) > 0;
    /* Nothing to fit, or kept already. A job asked for while this thread
     * was still storing its fit was not found then, so may not be playing */
    f = !job_empty(&job) ? kept_find(&job) : NULL;
    if (job_empty(&job) || f)
    {
        status.phase = EQ_FIT_IDLE;
        if (f && !(fit_live && playing == f
                   && folded == plays_folded(f, job.fold)))
            land(f, job.fold);
        return;
    }

    /* The exact set leaves the fit almost none of the CPU: the fit without
     * Hearing, if kept, else half the exact set */
    if (job.fold)
        base = kept_find_base(&job);
    if (!fit_live && !(base && play_fit(base, false)))
    {
        play_part(standin_owner);
        standin = true;
    }
    status.phase = EQ_FIT_FITTING;
    status.bands = job.n + job.nh[HEARING_LEFT] + job.nh[HEARING_RIGHT];
    status.since = began = current_tick;
    fit_overtime = false;
    cpu_boost(true);
    ne = job.n - job.nv;
    if (base)
    {
        k = base->count;
        vs_in = base->vs_in;
        memcpy(out, base->out, sizeof out);
    }
    else
    {
        k = ne ? eq_fit(job.in, ne, EQ_NUM_BANDS, job.fs, out, fit_abort)
               : EQ_FIT_NONE;
        /* Given up with nothing passing: If Too Many Bands decides, this
         * time; not kept, since the time depends on what else was playing */
        given_up = k == EQ_FIT_ABORTED && fit_overtime;
        if (given_up)
            k = EQ_FIT_NONE;
        /* Virtual Speakers' peaks fitted in too, kept where that saves a
         * filter on their own two. Only under ten, where the fit tries the
         * quick start alone: the long way costs many times the saving. */
        if (k > 0 && job.nv && k + job.nv - 1 < EQ_NUM_BANDS)
        {
            int kb = eq_fit(job.in, job.n, k + job.nv - 1, job.fs, both,
                            fit_abort);
            if (kb == EQ_FIT_ABORTED && !fit_overtime)
                k = kb;
            else if (kb > 0 && kb < k + job.nv)
            {
                k = kb;
                memcpy(out, both, sizeof out);
                vs_in = true;
            }
        }
        /* A fit with as many filters as the exact set only loses accuracy */
        if (k >= ne && !vs_in)
            k = EQ_FIT_NONE;
    }
    /* Then an ear at a time with Hearing's filters, in a time of its own.
     * Given up, the fit without them plays, not kept. */
    if (job.fold && k != EQ_FIT_ABORTED && !given_up)
    {
        int r;
        status.since = current_tick;
        fit_overtime = false;
        r = fold_fit(&job, k, vs_in, fk, fout);
        if (r == EQ_FIT_ABORTED && fit_overtime)
            given_up = true;
        else if (r == EQ_FIT_ABORTED)
            k = EQ_FIT_ABORTED;
        folds = r > 0;
    }
    cpu_boost(false);
    status.phase = EQ_FIT_IDLE;
    status.last_in = status.bands;
    status.last_out = k;
    status.last_vs = vs_in;
    status.last_folds = folds;
    status.last_fk[HEARING_LEFT] = fk[HEARING_LEFT];
    status.last_fk[HEARING_RIGHT] = fk[HEARING_RIGHT];
    status.last_overtime = given_up;
    status.last_ms = (current_tick - began) * 1000 / HZ;
    debug_log(DEBUG_LOG_TASKS, "EQ fit: %d bands to %d%s%s in %ld ms%s",
              status.bands, k, vs_in ? " with Virtual Speakers" : "",
              folds ? ", Hearing in, an ear each" : "",
              status.last_ms, given_up ? ", given up" : "");
    if (k == EQ_FIT_ABORTED)
    {
        /* Stopped with nothing changed (a shutdown that was called off):
         * the stand-in gives way to the exact set. A change queued the next
         * fit itself. */
        if (standin && fit_running == fit_gen)
            play_whole();
        return;
    }
    if (given_up)
    {
        lost.job = job;
        lost.count = k;
        lost.vs_in = vs_in;
        lost.folds = false;
        memcpy(lost.out, out, sizeof out);
        if (fit_running == fit_gen)
            land(&lost, false);
        return;
    }

    f = kept_slot();
    f->job = job;
    f->count = k;
    f->vs_in = vs_in;
    f->folds = folds;
    f->used = ++kept_clock;
    memcpy(f->out, out, sizeof out);
    memcpy(f->fk, fk, sizeof f->fk);
    memcpy(f->fout, fout, sizeof f->fout);
    kept_save();
    /* Something changed meanwhile: that asked for its own fit */
    if (fit_running != fit_gen)
        return;
    land(f, job.fold);
}

/** the list **/

#define LIST_FILES_MAX 48

/* Row 0 is Off; then the files, or one row saying where they go */
static struct
{
    char file[sizeof global_settings.eq_correction];
    enum corr_error err;
    int precut;                 /* tenths of a dB, with a flat EQ */
} files[LIST_FILES_MAX];
static int file_count;

static void read_files(void)
{
    static struct corr_filter scratch[EQ_CORRECTION_MAX];
    DIR *dir = opendir(EQ_CORRECTION_DIR);
    struct dirent *entry;

    file_count = 0;
    if (!dir)
        return;
    while ((entry = readdir(dir)) && file_count < LIST_FILES_MAX)
    {
        struct dirinfo info = dir_get_info(dir, entry);
        size_t len = strlen(entry->d_name);
        int i;

        /* A name starting with '.' is no correction: macOS's ._ files */
        if ((info.attribute & ATTR_DIRECTORY) || entry->d_name[0] == '.'
            || len < 5
            || len >= sizeof files[0].file
            || (strcasecmp(entry->d_name + len - 4, ".txt")
                && strcasecmp(entry->d_name + len - 4, ".cfg")))
            continue;
        for (i = file_count; i > 0
             && strcasecmp(files[i - 1].file, entry->d_name) > 0; i--)
            files[i] = files[i - 1];
        strmemccpy(files[i].file, entry->d_name, sizeof files[i].file);
        file_count++;
    }
    closedir(dir);
    for (int i = 0; i < file_count; i++)
    {
        static struct eq_band_setting dsp[EQ_CORRECTION_MAX];
        int n;
        files[i].err = read_correction(files[i].file, scratch, &n);
        to_dsp(scratch, n, dsp);
        files[i].precut = n ? eq_curve_headroom(eq_curve_peak(
            dsp, n, eq_dsp_frequency())) : 0;
    }
}

static const char *corr_get_name(int item, void *data, char *buf, size_t len)
{
    static const int reason[] = {
        [CORR_UNREADABLE] = LANG_EQ_CORRECTION_UNREADABLE,
        [CORR_TOO_MANY]   = LANG_EQ_CORRECTION_TOO_MANY,
        [CORR_BAD_FILTER] = LANG_EQ_CORRECTION_BAD_FILTER,
    };
    (void)data;
    if (item == 0)
        return str(LANG_OFF);
    if (file_count == 0)
        return str(LANG_EQ_CORRECTION_EMPTY);

    const char *file = files[item - 1].file;
    int stem = strlen(file) - 4, precut = files[item - 1].precut;
    /* What it costs in level, with Auto Headroom: a correction that lifts
     * the bass a lot turns everything down to make room */
    if (files[item - 1].err == CORR_OK && precut)
        snprintf(buf, len, "%.*s · -%d.%d dB", stem, file,
                 precut / 10, precut % 10);
    else if (files[item - 1].err == CORR_OK)
        snprintf(buf, len, "%.*s", stem, file);
    else
        snprintf(buf, len, "%.*s (%s)", stem, file,
                 str(reason[files[item - 1].err]));
    return buf;
}

static enum list_row_kind corr_get_kind(int item, void *data)
{
    (void)data;
    if (item == 0)
        return LIST_ROW_ACTION;
    return file_count ? LIST_ROW_FILE : LIST_ROW_PLAIN;
}

/* What was chosen before the list opened, put back on Menu */
static struct
{
    char file[sizeof global_settings.eq_correction];
    bool enabled;
    int auditioning;
} saved;

/* Row's file, or "" for Off; NULL for a row that cannot be played */
static const char *row_file(int row)
{
    if (row < 0)
        return NULL;
    if (row == 0)
        return "";
    if (file_count == 0 || files[row - 1].err != CORR_OK)
        return NULL;
    return files[row - 1].file;
}

static void play_row(int row)
{
    const char *file = row_file(row);

    if (file)
    {
        strmemccpy((char *)global_settings.eq_correction, file,
                   sizeof global_settings.eq_correction);
        global_settings.eq_enabled = file[0] || saved.enabled;
    }
    else
    {
        strmemccpy((char *)global_settings.eq_correction, saved.file,
                   sizeof global_settings.eq_correction);
        global_settings.eq_enabled = saved.enabled;
    }
    eq_audition();
}

static int corr_action(int action, struct gui_synclist *lists)
{
    if (action == ACTION_STD_MENU)
        return ACTION_STD_CANCEL;

    int sel = gui_synclist_get_sel_pos(lists);
    if (sel != saved.auditioning && action != ACTION_REDRAW)
    {
        saved.auditioning = sel;
        play_row(sel);
    }
    return action;
}

int eq_correction_screen(void)
{
    struct simplelist_info info;
    int current = 0;

    eq_correction_forget();     /* played as read now, as the list is */
    read_files();
    strmemccpy(saved.file, (const char *)global_settings.eq_correction,
               sizeof saved.file);
    saved.enabled = global_settings.eq_enabled;
    for (int i = 0; i < file_count; i++)
        if (saved.file[0] && !strcmp(files[i].file, saved.file))
            current = i + 1;
    saved.auditioning = current;    /* the row it opens on plays as it is */

    simplelist_info_init(&info, str(LANG_EQUALIZER_HEADPHONE_CORRECTION),
                         1 + (file_count ? file_count : 1), NULL);
    info.get_name = corr_get_name;
    info.get_kind = corr_get_kind;
    info.action_callback = corr_action;
    info.title_icon = Icon_EQ;
    info.selection = current;

    while (true)
    {
        bool usb = simplelist_show_list(&info);
        if (usb || info.selection < 0)
        {
            saved.auditioning = -1;
            play_row(-1);           /* row_file(-1) is NULL: put back */
            return usb ? MENU_ATTACHED_USB : 0;
        }
        if (row_file(info.selection))
            break;
        if (file_count)
        {
            static char why[MAX_PATH];
            splash(HZ * 2, corr_get_name(info.selection, NULL, why,
                                          sizeof why));
        }
    }
    play_row(info.selection);
    settings_save();
    return 0;
}

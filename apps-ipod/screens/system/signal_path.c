/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Signal Path: the playing track's way from its source to the output, drawn
 * as a line with a node for each stage that changes the sound. The wheel
 * travels along it; the music flows along it as a small waveform.
 *
 * Every stage is read from state the playback chain already keeps: the DSP's
 * stages, the pre-gain, the output stage's dither, the mixer's rate and the
 * sink. Nothing is measured but the playback level, and nothing runs while
 * the screen is closed.
 *
 * The line is drawn in the accent up to the first stage that changes the
 * samples, and thin and faint after it, so a bit-perfect path is accent end
 * to end. Volume on the built-in socket is the audio chip's, after the
 * samples, so it does not end it; neither does the volume of a USB DAC that
 * has its own control, nor a dock's or car's. With Dithering off the output
 * stage does not look at the low bits, so then it cannot be told: the line
 * after the source is dashed.
 *
 * The icons are two small RB12 files beside the binary (apps-ipod/fonts/),
 * read into a static buffer and drawn through the alpha blitter, never
 * through font_load(): that allocates, and an allocation while music plays
 * stops and rebuffers it.
 *
 * Parts, in order:
 *   - the stages: what each node is, and building the path
 *   - layout, colours and icons
 *   - drawing
 *   - motion: the slide between stages, the flow of the music
 *   - the input loop
 ****************************************************************************/

#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include "string-extra.h"
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "file.h"
#include "rbpaths.h"
#include "lcd.h"
#include "font.h"
#include "lang.h"
#include "audio.h"
#include "metadata.h"
#include "usb.h"
#include "pcm.h"
#include "pcm_sink.h"
#include "pcm_mixer.h"
#ifdef IPOD_ACCESSORY_PROTOCOL
/* Ahead of the DSP's headers, which quiet the DEBUGF it brings */
#include "iap/iap-core.h"   /* iap_docked */
#endif
#include "dsp_core.h"
#include "dsp_proc_entry.h"
#include "dsp_misc.h"
#include "pga.h"
#include "resample_halfband.h"
#include "room.h"                   /* ROOM_OFF */
#include "settings/settings.h"
#include "screens/settings/eq_correction.h"
#include "input/action.h"
#include "system/shutdown.h"        /* default_event_handler */
#include "draw/viewport.h"
#include "draw/color.h"
#include "draw/grey_art.h"
#include "skin/skin_albumart_color.h"
#ifdef HAVE_USB_HOST_AUDIO
#include "usb_host_audio.h"
#endif
#ifdef USB_ENABLE_AUDIO
#include "usbstack/usb_audio.h"
#endif
#include "signal_path.h"

/** the stages **/

/* Glyph order in the icon files, from 0x21 */
enum icon
{
    IC_FILE, IC_USB, IC_REPLAYGAIN, IC_LOWER, IC_RATE, IC_CROSSFEED,
    IC_ROOM, IC_EQ, IC_LOUDNESS, IC_PBE, IC_AFR, IC_SURROUND, IC_CHANNELS,
    IC_COMPRESSOR, IC_DITHER, IC_TONE, IC_HEADPHONES, IC_LINE_OUT,
    IC_SILENT, IC_VINYL, IC_COUNT
};

#define MAX_STAGES 19
#define DETAIL_LEN 40

struct stage
{
    unsigned char icon;
    bool alters;                /* changes the samples: bit-perfect ends here */
    const char *name;
    char detail[2][DETAIL_LEN];
};

struct path
{
    struct stage stage[MAX_STAGES];
    int count;
    int boundary;               /* the first stage that alters, or count */
    bool idle;                  /* nothing playing */
    bool unknown;               /* Dithering off: the low bits are unchecked */
    bool sound_card;            /* a computer plays through the player */
};

static void khz(char *buf, size_t size, unsigned long hz)
{
    if (hz % 1000)
        snprintf(buf, size, "%lu.%lu kHz", hz / 1000, hz % 1000 / 100);
    else
        snprintf(buf, size, "%lu kHz", hz / 1000);
}

static struct stage *add(struct path *p, int icon, bool alters,
                         const char *name)
{
    struct stage *s = &p->stage[p->count < MAX_STAGES ? p->count++
                                                      : MAX_STAGES - 1];
    s->icon = icon;
    s->alters = alters;
    s->name = name;
    s->detail[0][0] = s->detail[1][0] = '\0';
    return s;
}

static bool sound_card_playing(void)
{
#ifdef USB_ENABLE_AUDIO
    return usb_audio_get_active() && usb_audio_get_playing();
#else
    return false;
#endif
}

/* Enabled, and not skipped for the output that is playing */
static bool in_path(struct dsp_config *dsp, enum dsp_proc_ids id)
{
    return dsp_proc_enabled(dsp, id) &&
           !(dsp_proc_bypassed(dsp) & BIT_N(id));
}

static const int crossfeed_names[] = {
    LANG_OFF, LANG_CROSSFEED_MEIER, LANG_CROSSFEED_CUSTOM,
    LANG_CROSSFEED_VIRTUAL
};
static const int room_names[] = {
    LANG_OFF, LANG_ROOM_SMALL, LANG_ROOM_MEDIUM, LANG_ROOM_LARGE
};
static const int vinyl_noise_names[] = {
    LANG_OFF, LANG_VINYL_NOISE_LIGHT, LANG_VINYL_NOISE_MEDIUM,
    LANG_VINYL_NOISE_HEAVY
};
static const int channel_names[] = {
    LANG_CHANNEL_STEREO, LANG_CHANNEL_MONO, LANG_CHANNEL_CUSTOM,
    LANG_CHANNEL_LEFT, LANG_CHANNEL_RIGHT, LANG_CHANNEL_KARAOKE,
    LANG_CHANNEL_SWAP
};
static const int gain_names[] = {
    LANG_TRACK_GAIN, LANG_ALBUM_GAIN, LANG_SHUFFLE_GAIN
};

static const char *choice(const int *ids, int count, int value)
{
    return value >= 0 && value < count ? (const char *)str(ids[value]) : "";
}

/* The source: the file, the computer, or nothing */
static void add_source(struct path *p, unsigned long *rate)
{
    struct mp3entry *id3 = audio_current_track();
    struct stage *s;
    char hz[16];

    if (p->sound_card)
    {
#ifdef USB_ENABLE_AUDIO
        *rate = usb_audio_get_playback_sampling_frequency();
#endif
        s = add(p, IC_USB, false, str(LANG_SIGNAL_PATH_COMPUTER));
        khz(hz, sizeof hz, *rate);
        snprintf(s->detail[0], DETAIL_LEN, str(LANG_SIGNAL_PATH_OVER_USB_16),
                 hz);
    }
    else if ((audio_status() & AUDIO_STATUS_PLAY) && id3)
    {
        *rate = id3->frequency;
        s = add(p, IC_FILE, false, str(LANG_SIGNAL_PATH_SOURCE));
        khz(hz, sizeof hz, *rate);
        snprintf(s->detail[0], DETAIL_LEN, "%s, %s",
                 audio_formats[id3->codectype].label, hz);
    }
    else
    {
        p->idle = true;
        s = add(p, IC_SILENT, false, str(LANG_SIGNAL_PATH_IDLE));
        strlcpy(s->detail[0], str(LANG_SIGNAL_PATH_START), DETAIL_LEN);
    }
}

/* Everything between the source and the output that alters the samples,
 * in the order the chain applies it */
static void add_changes(struct path *p, unsigned long rate)
{
    struct dsp_config *dsp = dsp_get_config(CODEC_IDX_AUDIO);
    struct stage *s;
    char from[16], to[16];

    if (pga_gain_enabled(PGA_REPLAYGAIN))
    {
        s = add(p, IC_REPLAYGAIN, true, str(LANG_REPLAYGAIN));
        strlcpy(s->detail[0], choice(gain_names, ARRAYLEN(gain_names),
                global_settings.replaygain_settings.type), DETAIL_LEN);
    }
    if (pga_gain_enabled(PGA_EQ_PRECUT))
        strlcpy(add(p, IC_LOWER, true,
                    str(LANG_SIGNAL_PATH_LOWERED))->detail[0],
                str(LANG_SIGNAL_PATH_FOR_EQ), DETAIL_LEN);
    if (pga_gain_enabled(PGA_TONE_PRECUT))
        strlcpy(add(p, IC_LOWER, true,
                    str(LANG_SIGNAL_PATH_LOWERED))->detail[0],
                str(LANG_SIGNAL_PATH_FOR_TONE), DETAIL_LEN);

    if (dsp_proc_active(dsp, DSP_PROC_RESAMPLE))
    {
        s = add(p, IC_RATE, true, str(LANG_SIGNAL_PATH_RATE));
        khz(from, sizeof from, rate);
        khz(to, sizeof to, mixer_get_frequency());
        snprintf(s->detail[0], DETAIL_LEN, str(LANG_SIGNAL_PATH_RATE_TO),
                 from, to);
        if (halfband_active(CODEC_IDX_AUDIO))
            strlcpy(s->detail[1], str(LANG_SIGNAL_PATH_FILTERED), DETAIL_LEN);
    }

    /* Vinyl stays active once used, passing the sound through when off */
    if (global_settings.vinyl &&
        !(dsp_proc_bypassed(dsp) & BIT_N(DSP_PROC_VINYL)))
    {
        s = add(p, IC_VINYL, true, str(LANG_VINYL));
        snprintf(s->detail[0], DETAIL_LEN, "%s: %s", str(LANG_VINYL_NOISE),
                 choice(vinyl_noise_names, ARRAYLEN(vinyl_noise_names),
                        global_settings.vinyl_noise));
        if (global_settings.vinyl_wow)
            strlcpy(s->detail[1], str(LANG_VINYL_WOW), DETAIL_LEN);
    }
    if (in_path(dsp, DSP_PROC_CROSSFEED))
        strlcpy(add(p, IC_CROSSFEED, true, str(LANG_CROSSFEED))->detail[0],
                choice(crossfeed_names, ARRAYLEN(crossfeed_names),
                       global_settings.crossfeed), DETAIL_LEN);
    /* Room stays active once used, passing the sound through when Off */
    if (global_settings.room != ROOM_OFF &&
        !(dsp_proc_bypassed(dsp) & BIT_N(DSP_PROC_ROOM)))
        strlcpy(add(p, IC_ROOM, true, str(LANG_ROOM))->detail[0],
                choice(room_names, ARRAYLEN(room_names),
                       global_settings.room), DETAIL_LEN);
    if (in_path(dsp, DSP_PROC_EQUALIZER))
    {
        /* With a correction, what it is and how many filters run: a fit
         * of it and the owner's bands is ten at most */
        s = add(p, IC_EQ, true, str(LANG_EQUALIZER));
        if (eq_correction_name(s->detail[0], DETAIL_LEN))
            snprintf(s->detail[1], DETAIL_LEN, str(LANG_EQ_FILTERS_RUNNING),
                     eq_correction_running());
    }
    if (in_path(dsp, DSP_PROC_LOUDNESS))
        add(p, IC_LOUDNESS, true, str(LANG_LOUDNESS));
    if (in_path(dsp, DSP_PROC_PBE))
        add(p, IC_PBE, true, str(LANG_PBE));
    if (in_path(dsp, DSP_PROC_AFR))
        add(p, IC_AFR, true, str(LANG_AFR));
    if (in_path(dsp, DSP_PROC_SURROUND))
        add(p, IC_SURROUND, true, str(LANG_SURROUND));
    if (in_path(dsp, DSP_PROC_CHANNEL_MODE))
    {
        if (global_settings.channel_config == SOUND_CHAN_CUSTOM)
            snprintf(add(p, IC_CHANNELS, true,
                         str(LANG_STEREO_WIDTH))->detail[0],
                     DETAIL_LEN, "%d%%", global_settings.stereo_width);
        else
            strlcpy(add(p, IC_CHANNELS, true,
                        str(LANG_CHANNEL_CONFIGURATION))->detail[0],
                    choice(channel_names, ARRAYLEN(channel_names),
                           global_settings.channel_config), DETAIL_LEN);
    }
    if (in_path(dsp, DSP_PROC_COMPRESSOR))
        add(p, IC_COMPRESSOR, true, str(LANG_COMPRESSOR));

    /* Whether the last block was dithered: paused, no block is, so the
     * answer from the last time one was is kept */
    static bool dithered;
    if (!(audio_status() & AUDIO_STATUS_PAUSE) || p->sound_card)
        dithered = dsp_dither_active();
    if (dithered)
        strlcpy(add(p, IC_DITHER, true,
                    str(LANG_SIGNAL_PATH_DITHER))->detail[0],
                str(LANG_SIGNAL_PATH_ROUNDED), DETAIL_LEN);

#ifdef HAVE_USB_HOST_AUDIO
    if (pcm_current_sink() == PCM_SINK_USB_HOST)
    {
        const struct usb_host_audio_status *a = usb_host_audio_get_status();
        if (a->sample_cb != 0)
            snprintf(add(p, IC_LOWER, true, str(LANG_VOLUME))->detail[0],
                     DETAIL_LEN, str(LANG_SIGNAL_PATH_DB_IN_SAMPLES),
                     a->sample_cb / 10);
    }
#endif

    /* The tone controls are the codec's own, so they reach only the
     * built-in socket */
    if (pcm_current_sink() == PCM_SINK_BUILTIN &&
        (global_settings.bass != 0 || global_settings.treble != 0))
        strlcpy(add(p, IC_TONE, true, str(LANG_SIGNAL_PATH_TONE))->detail[0],
                str(LANG_SIGNAL_PATH_IN_CHIP), DETAIL_LEN);
}

/* The output, and where its volume is applied */
static void add_output(struct path *p)
{
    struct stage *s;
    char hz[16];

    khz(hz, sizeof hz, mixer_get_frequency());
    switch (pcm_current_sink())
    {
#ifdef USB_ENABLE_IAP
    case PCM_SINK_IAP:
        s = add(p, IC_USB, false, str(LANG_SIGNAL_PATH_DOCK_OR_CAR));
        snprintf(s->detail[0], DETAIL_LEN, str(LANG_SIGNAL_PATH_OVER_USB), hz);
        strlcpy(s->detail[1], str(LANG_SIGNAL_PATH_VOL_DOCK), DETAIL_LEN);
        return;
#endif
#ifdef HAVE_USB_HOST_AUDIO
    case PCM_SINK_USB_HOST:
        s = add(p, IC_USB, false, str(LANG_SIGNAL_PATH_USB_DAC));
        snprintf(s->detail[0], DETAIL_LEN, str(LANG_SIGNAL_PATH_16_BIT), hz);
        strlcpy(s->detail[1], str(usb_host_audio_get_status()->dac_volume ?
                                  LANG_SIGNAL_PATH_VOL_DAC :
                                  LANG_SIGNAL_PATH_VOL_SAMPLES), DETAIL_LEN);
        return;
#endif
    default:
        break;
    }

#ifdef IPOD_ACCESSORY_PROTOCOL
    /* A serial dock takes the built-in output's line out */
    if (iap_docked())
        s = add(p, IC_LINE_OUT, false, str(LANG_SIGNAL_PATH_DOCK_LINE_OUT));
    else
#endif
        s = add(p, IC_HEADPHONES, false, str(LANG_SIGNAL_PATH_HEADPHONES));

    if (p->idle)
    {
        strlcpy(s->detail[0], str(LANG_SIGNAL_PATH_VOL_CHIP), DETAIL_LEN);
        return;
    }
    snprintf(s->detail[0], DETAIL_LEN, str(LANG_SIGNAL_PATH_16_BIT), hz);
#ifdef USB_ENABLE_AUDIO
    if (p->sound_card && usb_audio_get_muted())
    {
        s->icon = IC_SILENT;
        strlcpy(s->detail[1], str(LANG_SIGNAL_PATH_MUTED), DETAIL_LEN);
        return;
    }
#endif
    strlcpy(s->detail[1], str(p->sound_card ? LANG_SIGNAL_PATH_VOL_COMPUTER
                                            : LANG_SIGNAL_PATH_VOL_CHIP),
            DETAIL_LEN);
}

static void collect(struct path *p)
{
    unsigned long rate = 0;

    p->count = 0;
    p->idle = false;
    p->sound_card = sound_card_playing();

    add_source(p, &rate);
    if (!p->idle)
        add_changes(p, rate);
    add_output(p);

    p->boundary = p->count;
    for (int i = 0; i < p->count; i++)
        if (p->stage[i].alters)
        {
            p->boundary = i;
            break;
        }
    p->unknown = !p->idle && p->boundary == p->count &&
                 dsp_dither_mode() == DITHER_OFF;
}

/** layout, colours and icons **/

/* The timeline's geometry for each screen; text rows come from the font */
#if LCD_HEIGHT >= 240
#define OV_Y        14          /* the overview's line */
#define LINE_Y      92          /* the timeline */
#define R_SEL       26          /* the current node */
#define R_NEAR      18          /* the others */
#define GAP         110         /* between nodes */
#define BAR_STEP    4           /* the waveform's bars */
#define BAR_W       2
#define BAR_AMP     22
#define THICK       3           /* the untouched line */
#define RING        2
#define DOT_SEL     4
#define DOT         2
#define ICON_PATH   ROCKBOX_DIR "/fonts/24-signal-path.fnt"
#else
#define OV_Y        6
#define LINE_Y      44
#define R_SEL       14
#define R_NEAR      12
#define GAP         56
#define BAR_STEP    2
#define BAR_W       1
#define BAR_AMP     11
#define THICK       2
#define RING        1
#define DOT_SEL     2
#define DOT         1
#define ICON_PATH   ROCKBOX_DIR "/fonts/20-signal-path.fnt"
#endif

#define BAND_TOP    (LINE_Y - R_SEL - 2)
#define BAND_H      (2 * R_SEL + 5)
#define SLOTS       (LCD_WIDTH / BAR_STEP + 1)

#define SLIDE_TICKS (HZ * 24 / 100)     /* 240 ms */
#define BUMP_TICKS  (HZ * 24 / 100)
#define BUMP_PX     6
#define FLOW_TICKS  (HZ / 20)           /* one bar slot per 50 ms */

static struct
{
    unsigned fg, bg, accent, dim, faint, surface, bar_on;
    int font_ui, font_bold, h;
    int card_y, card_lines;
} ui;

/* As the EQ editor takes them. The 4G keeps to the panel's own greys, each
 * off the ground's, or every fill and edge is dithered. */
static void load_colours(void)
{
    ui.fg = dynamic_colors_resolve(global_settings.fg_color);
    ui.bg = dynamic_colors_resolve(global_settings.bg_color);
    ui.accent = dynamic_colors_resolve(global_settings.lss_color);
    if (color_contrast(ui.accent, ui.bg) < 300)
        ui.accent = ui.fg;
    ui.dim = color_blend(ui.fg, ui.bg, 100);
    ui.faint = ui.dim;
    ui.surface = color_blend(ui.bg, ui.fg, 28);
    ui.bar_on = ui.accent;
#ifdef HAVE_LCD_SHADOW_GREY
    ui.bg = grey_exact(ui.bg);
    ui.fg = grey_exact_apart(ui.fg, ui.bg);
    ui.accent = ui.fg;
    ui.dim = grey_exact_apart(ui.dim, ui.bg);
    ui.faint = grey_exact_apart(color_blend(ui.fg, ui.bg, 190), ui.bg);
    ui.surface = ui.bg;
    ui.bar_on = ui.dim;
#endif
}

/* The card sits above the foot, as many lines of it as fit below the
 * timeline: the name, then up to two details */
static void load_layout(void)
{
    ui.font_ui = screens[SCREEN_MAIN].getuifont();
    ui.font_bold = font_get_ui_bold();
    if (ui.font_bold < 0)
        ui.font_bold = ui.font_ui;
    ui.h = font_get(ui.font_ui)->height;

    int foot = LCD_HEIGHT / 12;
    ui.card_lines = 3;
    while (ui.card_lines > 1 &&
           LCD_HEIGHT - foot - ui.card_lines * ui.h < LINE_Y + R_SEL + 2)
        ui.card_lines--;
    ui.card_y = LCD_HEIGHT - foot - ui.card_lines * ui.h;
    if (ui.card_y < LINE_Y + R_SEL + 2)
        ui.card_y = LINE_Y + R_SEL + 2;
}

static struct
{
    unsigned char buf[6656];
    const unsigned char *glyph[IC_COUNT];
    int size;                   /* every glyph is size by size */
} icons;

static unsigned rd16(const unsigned char *p)
{
    return p[0] | p[1] << 8;
}

static unsigned long rd32(const unsigned char *p)
{
    return rd16(p) | (unsigned long)rd16(p + 2) << 16;
}

/* An RB12 file of square 4bpp glyphs from 0x21. Missing or not that, the
 * nodes are simply empty. */
static void icons_load(void)
{
    const unsigned char *b = icons.buf;
    int fd = open(ICON_PATH, O_RDONLY);
    ssize_t n = fd >= 0 ? read(fd, icons.buf, sizeof icons.buf) : -1;

    if (fd >= 0)
        close(fd);
    memset(icons.glyph, 0, sizeof icons.glyph);
    if (n < 36 || memcmp(b, "RB12", 4) || rd16(b + 10) != 1)
        return;

    unsigned long first = rd32(b + 12), size = rd32(b + 20);
    unsigned long nbits = rd32(b + 24);
    int h = rd16(b + 6);
    size_t offs = (36 + nbits + 1) & ~1, widths = offs + 2 * size;

    if (nbits >= 0xFFDB || widths + size > (size_t)n || first > 0x21 ||
        first + size < 0x21 + IC_COUNT)
        return;
    for (int i = 0; i < IC_COUNT; i++)
    {
        unsigned long at = rd16(b + offs + 2 * (0x21 + i - first));
        if (b[widths + 0x21 + i - first] != h ||
            at + (h * h + 1) / 2 > nbits)
            return;
        icons.glyph[i] = b + 36 + at;
    }
    icons.size = h;
}

/** drawing **/

static int isqrt(int v)
{
    int r = 0;
    while ((r + 1) * (r + 1) <= v)
        r++;
    return r;
}

/* Filled, centred on a pixel. Anti-aliased in colour; on the 4G hard-edged,
 * since an edge blended between two greys is a grey the panel dithers. */
static void fill_circle(int cx, int cy, int r, unsigned colour)
{
    lcd_set_foreground(colour);
#ifdef HAVE_LCD_SHADOW_GREY
    /* Out to r + 1/2, or each extreme row is a one-pixel nub */
    for (int dy = -r; dy <= r; dy++)
    {
        int half = isqrt(r * r + r - dy * dy);
        lcd_hline(cx - half, cx + half, cy + dy);
    }
#else
    /* Coverage in sixteenths of a pixel, as the EQ editor's: r + 1/2 less
     * the distance, without a square root */
    int r16 = r * 16 + 8;
    for (int dy = -r - 1; dy <= r + 1; dy++)
    {
        int run = 0;
        for (int dx = -r - 1; dx <= r + 2; dx++)
        {
            int e = dx > r + 1 ? 0
                  : r16 * r16 - dx * dx * 256 - dy * dy * 256;
            int cov = e <= 0 ? 0
                    : (e * LCD_BLEND_OPAQUE + 16 * r16) / (32 * r16);
            if (cov >= LCD_BLEND_OPAQUE)
            {
                run++;
                continue;
            }
            if (run)
                lcd_hline(cx + dx - run, cx + dx - 1, cy + dy);
            run = 0;
            if (cov > 0)
                lcd_blendrect(cx + dx, cy + dy, 1, 1, cov);
        }
    }
#endif
}

static void dashed(int x1, int x2, int y, int dash)
{
    for (int x = x1; x <= x2; x += 2 * dash)
        lcd_hline(x, MIN(x + dash - 1, x2), y);
}

/* One line of text, centred, cut to the screen at a character boundary */
static void text_centred(int font, int y, unsigned colour, const char *s)
{
    const unsigned char *u = (const unsigned char *)s;
    char buf[DETAIL_LEN + 8];
    int w, len, i;

    lcd_setfont(font);
    /* Room for the "...", and no part of a character at the end: the
     * detail's own buffer may have cut one */
    len = MIN(strlen(s), sizeof buf - 4);
    for (i = len; i > 0 && (u[i - 1] & 0xc0) == 0x80; i--)
        ;
    if (i > 0 && u[i - 1] >= 0xc0 &&
        len - i + 1 < (u[i - 1] >= 0xf0 ? 4 : u[i - 1] >= 0xe0 ? 3 : 2))
        len = i - 1;
    memcpy(buf, s, len);
    strcpy(buf + len, s[len] ? "..." : "");
    lcd_getstringsize(buf, &w, NULL);
    while (len > 0 && w > LCD_WIDTH - 12)
    {
        do
            len--;
        while (len > 0 && (buf[len] & 0xc0) == 0x80);
        strcpy(buf + len, "...");
        lcd_getstringsize(buf, &w, NULL);
    }
    lcd_set_drawmode(DRMODE_FG);
    lcd_set_foreground(colour);
    lcd_putsxy((LCD_WIDTH - w) / 2, y, buf);
    lcd_set_drawmode(DRMODE_SOLID);
}

/* Before the first stage that alters, on a path that can be told */
static bool untouched(const struct path *p, int i)
{
    return !p->idle && !p->unknown && i < p->boundary;
}

static void draw_icon(int icon, int cx, int cy, unsigned colour)
{
    int s = icons.size;

    if (!icons.glyph[icon])
        return;
    lcd_set_drawmode(DRMODE_FG);
    lcd_set_foreground(colour);
    lcd_alpha_bitmap_part(icons.glyph[icon], 0, 0, s,
                          cx - s / 2, cy - s / 2, s, s);
    lcd_set_drawmode(DRMODE_SOLID);
}

static struct path path;
static int sel;                 /* the stage the cursor is on */
static int cam;                 /* the centred place, in 256ths of a stage */
static int bump;                /* the end-of-path nudge, in pixels */
static unsigned char level[SLOTS];  /* the waveform, newest at the left */

/* The whole path in a row across the top: one dot per stage */
static void draw_overview(void)
{
    const struct path *p = &path;
    int x0 = 12, x1 = LCD_WIDTH - 12, n = p->count;
    int bx = n > 1 ? x0 + (x1 - x0) * MIN(p->boundary, n - 1) / (n - 1) : x0;

    if (p->idle || p->unknown)
    {
        lcd_set_foreground(ui.faint);
        dashed(x0, x1, OV_Y, 3);
    }
    else
    {
        lcd_set_foreground(ui.accent);
        lcd_fillrect(x0, OV_Y - 1, (p->boundary >= n ? x1 : bx) - x0, 2);
        if (p->boundary < n)
        {
            lcd_set_foreground(ui.faint);
            lcd_hline(bx, x1, OV_Y);
        }
    }
    for (int i = 0; i < n; i++)
    {
        int x = n > 1 ? x0 + (x1 - x0) * i / (n - 1) : x0;
        fill_circle(x, OV_Y, i == sel ? DOT_SEL : DOT,
                    i == sel ? ui.fg : untouched(p, i) ? ui.accent : ui.faint);
    }
}

static int node_x(int i)
{
    return LCD_WIDTH / 2 + (i * 256 - cam) * GAP / 256 + bump;
}

/* The line, the music on it, and the nodes over both */
static void draw_timeline(void)
{
    const struct path *p = &path;
    int n = p->count;
    int src = node_x(0), out = node_x(n - 1);
    int bnd = p->boundary < n ? node_x(p->boundary) : out + LCD_WIDTH;

    lcd_set_foreground(ui.bg);
    lcd_fillrect(0, BAND_TOP, LCD_WIDTH, BAND_H);

    if (p->idle || p->unknown)
    {
        lcd_set_foreground(ui.faint);
        dashed(src, out, LINE_Y, LCD_HEIGHT >= 240 ? 6 : 3);
    }
    else
    {
        lcd_set_foreground(ui.accent);
        lcd_fillrect(src, LINE_Y - THICK / 2, MIN(bnd, out) - src, THICK);
        if (p->boundary < n)
        {
            lcd_set_foreground(ui.faint);
            lcd_hline(bnd, out, LINE_Y);
        }
    }

    if (!p->idle)
        for (int k = 0; k < SLOTS; k++)
        {
            int x = k * BAR_STEP, a = MAX(1, level[k]);
            if (x < src || x > out)
                continue;
            lcd_set_foreground(x < bnd && !p->unknown ? ui.bar_on : ui.faint);
            lcd_fillrect(x, LINE_Y - a, BAR_W, 2 * a + 1);
        }

    for (int i = 0; i < n; i++)
    {
        int x = node_x(i), d = i * 256 - cam;
        int t = 256 - MIN(256, d < 0 ? -d : d);
        int r = R_NEAR + (R_SEL - R_NEAR) * t / 256;
        bool current = i == sel && t > 128;
        unsigned side = untouched(p, i) ? ui.accent : ui.faint;

        if (x < -r || x > LCD_WIDTH + r)
            continue;
        if (current)
        {
#ifdef HAVE_LCD_SHADOW_GREY
            fill_circle(x, LINE_Y, r, ui.fg);
#else
            fill_circle(x, LINE_Y, r, side);
#endif
        }
        else
        {
            fill_circle(x, LINE_Y, r, side);
            fill_circle(x, LINE_Y, r - RING, ui.surface);
        }
        draw_icon(p->stage[i].icon, x, LINE_Y, current ? ui.bg : ui.fg);
    }
}

static void draw_card(void)
{
    const struct stage *s = &path.stage[sel];
    int y = ui.card_y;

    lcd_set_foreground(ui.bg);
    lcd_fillrect(0, BAND_TOP + BAND_H, LCD_WIDTH,
                 LCD_HEIGHT - BAND_TOP - BAND_H);
    /* With no bold face the name stands out by colour instead */
    text_centred(ui.font_bold, y,
                 ui.font_bold != ui.font_ui ? ui.fg : ui.accent, s->name);
    for (int j = 0; j < 2 && j + 1 < ui.card_lines; j++)
        if (s->detail[j][0])
            text_centred(ui.font_ui, y += ui.h, ui.dim, s->detail[j]);
}

/* Only the timeline changes as the music flows; the rest is drawn and sent
 * when the cursor or the path changes */
static void draw(bool whole)
{
    lcd_set_viewport(NULL);
    lcd_set_backdrop(NULL);
    lcd_set_drawmode(DRMODE_SOLID);
    if (whole)
    {
        lcd_set_foreground(ui.bg);
        lcd_fillrect(0, 0, LCD_WIDTH, BAND_TOP);
        draw_overview();
        draw_card();
    }
    draw_timeline();
    lcd_setfont(FONT_UI);
    if (whole)
        lcd_update();
    else
        lcd_update_rect(0, BAND_TOP, LCD_WIDTH, BAND_H);
}

/** motion **/

static struct
{
    long slide_at, bump_at;     /* when each began; 0 when still */
    int slide_from, bump_dir;
    long flow_at;               /* the last slot's time */
    int hi, lo;                 /* the music's recent loudest and quietest */
} mo;

/* The playback level as a bar's half-height. The bars span the music's
 * range over the last few seconds rather than full scale, so the beat shows
 * in music mastered loud; a steady tone is a low, flat band. */
static int sample_level(bool sound_card)
{
    struct pcm_peaks peaks = { 0, 0, 0, 0 };
    enum pcm_mixer_channel ch = PCM_MIXER_CHAN_PLAYBACK;
    int s, range;

#ifdef USB_ENABLE_AUDIO
    if (sound_card)
        ch = PCM_MIXER_CHAN_USBAUDIO;
#else
    (void)sound_card;
#endif
    mixer_channel_calculate_peaks(ch, &peaks);
    /* The square root, in sixteenths: 0 to 2896 */
    s = 16 * isqrt(MIN(32767u, MAX(peaks.left, peaks.right)));

    /* Each edge jumps out to a new extreme and creeps back in about 1.6 s */
    if (!mo.hi)
        mo.lo = s;
    if (s > mo.hi)
        mo.hi = s;
    else
        mo.hi -= (mo.hi - s) / 32;
    if (s < mo.lo)
        mo.lo = s;
    else
        mo.lo += (s - mo.lo) / 32;

    if (s < 16 * 8)             /* below -54 dB: silence */
        return 0;
    range = MAX(mo.hi - mo.lo, 16 * 24);
    return BAR_AMP * (4 * range + 12 * (s - mo.lo)) / (16 * range);
}

static void flow(bool flowing)
{
    long now = current_tick;

    if (!flowing)
    {
        mo.flow_at = now;
        return;
    }
    /* After a pause or a stall, one slot rather than a burst */
    if (now - mo.flow_at > 4 * FLOW_TICKS)
        mo.flow_at = now - FLOW_TICKS;
    while (now - mo.flow_at >= FLOW_TICKS)
    {
        memmove(level + 1, level, SLOTS - 1);
        level[0] = sample_level(path.sound_card);
        mo.flow_at += FLOW_TICKS;
    }
}

/* True while either movement is under way */
static bool animate(void)
{
    long now = current_tick;
    bool moving = false;

    if (mo.slide_at)
    {
        int p = (now - mo.slide_at) * 256 / SLIDE_TICKS;
        if (p >= 256)
        {
            cam = sel * 256;
            mo.slide_at = 0;
        }
        else
        {
            /* Ease out, cubic */
            int q = 256 - p;
            int e = 256 - q * q / 256 * q / 256;
            cam = mo.slide_from + (sel * 256 - mo.slide_from) * e / 256;
            moving = true;
        }
    }
    if (mo.bump_at)
    {
        int p = (now - mo.bump_at) * 256 / BUMP_TICKS;
        if (p >= 256)
        {
            bump = 0;
            mo.bump_at = 0;
        }
        else
        {
            bump = -mo.bump_dir * BUMP_PX * 4 * p * (256 - p) / 65536;
            moving = true;
        }
    }
    return moving;
}

/* A move past either end nudges the line and settles back */
static bool step(int d)
{
    int to = sel + d;

    if (to < 0 || to >= path.count)
    {
        mo.bump_dir = d;
        mo.bump_at = current_tick | 1;
        return false;
    }
    mo.slide_from = cam;
    mo.slide_at = current_tick | 1;
    sel = to;
    return true;
}

/* A new path keeps the cursor on the same stage if it is still there */
static void refresh(void)
{
    int icon = path.count ? path.stage[sel].icon : -1;
    const char *name = path.count ? path.stage[sel].name : NULL;

    collect(&path);
    for (int i = 0; i < path.count; i++)
        if (path.stage[i].icon == icon && path.stage[i].name == name)
        {
            if (i != sel)
                cam += (i - sel) * 256;
            sel = i;
            return;
        }
    sel = MIN(sel, path.count - 1);
    cam = sel * 256;
    mo.slide_at = 0;
}

/** the input loop **/

bool signal_path_screen(void)
{
    struct viewport vp;
    bool ret = false, whole = true, boosted = false;
    long next_collect;

    icons_load();
    load_colours();
    load_layout();
    memset(level, 0, sizeof level);
    memset(&mo, 0, sizeof mo);
    sel = cam = bump = 0;
    collect(&path);
    next_collect = current_tick + HZ;
    mo.flow_at = current_tick;

    viewportmanager_theme_enable(SCREEN_MAIN, false, &vp);

    while (true)
    {
        bool playing, flowing, moving;
        int action;

        if (TIME_AFTER(current_tick, next_collect))
        {
            refresh();
#ifndef HAVE_LCD_SHADOW_GREY
            if (dynamic_colors_needs_repaint())
                load_colours();
#endif
            next_collect = current_tick + HZ;
            whole = true;
        }

        playing = !path.idle;
        flowing = path.sound_card ||
                  (playing && !(audio_status() & AUDIO_STATUS_PAUSE));
        if (!playing)
            memset(level, 0, sizeof level);

#ifdef HAVE_ADJUSTABLE_CPU_FREQ
        /* Unboosted, the 6G draws at a quarter of its clock */
        if (flowing != boosted)
        {
            cpu_boost(flowing);
            boosted = flowing;
        }
#else
        (void)boosted;
#endif

        flow(flowing);
        moving = animate();
        draw(whole);
        whole = false;

        action = get_action(CONTEXT_STD, moving ? HZ / 50
                                       : flowing ? FLOW_TICKS : HZ / 2);
        switch (action)
        {
        case ACTION_STD_NEXT:
        case ACTION_STD_NEXTREPEAT:
        case ACTION_STD_OK:
            whole = step(1);
            break;
        case ACTION_STD_PREV:
        case ACTION_STD_PREVREPEAT:
            whole = step(-1);
            break;
        case ACTION_STD_CANCEL:
            goto done;
        case ACTION_STD_MENU:
            ret = true;
            goto done;
        case ACTION_REDRAW:
            whole = true;
            break;
        case ACTION_NONE:
            break;
        default:
            if (default_event_handler(action) == SYS_USB_CONNECTED)
            {
                ret = true;
                goto done;
            }
            break;
        }
    }

done:
#ifdef HAVE_ADJUSTABLE_CPU_FREQ
    if (boosted)
        cpu_boost(false);
#endif
    lcd_setfont(FONT_UI);
    viewportmanager_theme_undo(SCREEN_MAIN, true);
    return ret;
}

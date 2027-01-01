/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The FM screen's tags. Upstream's radio tags read the tuner's needle and
 * the stations (playlist/stations.c) where they read a tuner chip: the
 * frequency, the station heard (%tt, "tuned"), the presets, and
 * RDS's name and text as the station and what it is playing. %tr's signal
 * is how clearly the station comes in, printed as a made-up dBuV figure. %tP marks the stations on
 * the band.
 *
 * Outside the tuner they read the station playing, or paused, as if the
 * needle were locked on it, so a .sbs can show the radio; with none they are
 * empty, all but %tx and the band's ends and signal range, which never
 * change. The needle's %pb and %tP are the tuner's alone.
 ****************************************************************************/

#include <stdio.h>
#include <string.h>
#include "config.h"
#include "system.h"
#include "core_alloc.h"
#include "audio.h"
#include "metadata.h"
#include "wps_internals.h"
#include "custom_tokens.h"
#include "playlist/stations.h"
#include "screens/playback/radio_tuner.h"
#include "skin_radio.h"

/* %tr's figure, from between stations to on one */
#define DBUV_MIN    20
#define DBUV_MAX    65

static const char *tenths(int freq, char *buf, int size)
{
    snprintf(buf, size, "%d.%d", freq / 10, freq % 10);
    return buf;
}

static const char *number(int n, char *buf, int size, int *intval)
{
    if (intval)
        *intval = n;
    snprintf(buf, size, "%d", n);
    return buf;
}

/* The tuner's needle, or outside it the station playing, locked on */
static const struct radio_dial *dial(void)
{
    static struct radio_dial playing;
    const struct radio_dial *d = radio_tuner_dial();

    if (d != NULL)
        return d;
    playing.station = stations_playing();
    if (playing.station < 0)
        return NULL;
    playing.freq = stations_freq(playing.station);
    playing.signal = 1000;
    return &playing;
}

const char *radio_skin_token(struct wps_token *token, int offset,
                             char *buf, int buf_size, int limit, int *intval)
{
    const struct radio_dial *d = dial();
    struct mp3entry *id3;
    int count, n;

    switch (token->type)
    {
    case SKIN_TOKEN_TUNER_MINFREQ:
        return tenths(STATION_FREQ_LO, buf, buf_size);
    case SKIN_TOKEN_TUNER_MAXFREQ:
        return tenths(STATION_FREQ_HI, buf, buf_size);
    case SKIN_TOKEN_TUNER_RSSI_MIN:
        return number(DBUV_MIN, buf, buf_size, intval);
    case SKIN_TOKEN_TUNER_RSSI_MAX:
        return number(DBUV_MAX, buf, buf_size, intval);
    case SKIN_TOKEN_HAVE_RDS:
        return "t";
    case SKIN_TOKEN_TUNER_SCANMODE:
        return NULL;            /* the tuner does not scan */
    default:
        break;
    }
    if (d == NULL)
        return NULL;

    switch (token->type)
    {
    case SKIN_TOKEN_TUNER_TUNED:
        return d->station >= 0 ? "t" : NULL;
    case SKIN_TOKEN_TUNER_STEREO:
        return d->station >= 0 && stations_playing() == d->station
               && (audio_status() & AUDIO_STATUS_PLAY)
               && !(audio_status() & AUDIO_STATUS_PAUSE) ? "s" : NULL;
    case SKIN_TOKEN_TUNER_CURFREQ:
        return tenths(d->freq, buf, buf_size);
    case SKIN_TOKEN_TUNER_RSSI:
        n = DBUV_MIN + d->signal * (DBUV_MAX - DBUV_MIN) / 1000;
        snprintf(buf, buf_size, "%d", n);
        if (intval)
            *intval = limit == TOKEN_VALUE_ONLY
                      ? n : 1 + (limit - 1) * d->signal / 1000;
        return buf;
    case SKIN_TOKEN_PRESET_NAME:
    case SKIN_TOKEN_PRESET_FREQ:
    case SKIN_TOKEN_PRESET_ID:
        count = stations_count();
        if (d->station < 0 || count == 0)
            return NULL;
        n = (d->station + offset) % count;
        if (n < 0)
            n += count;
        if (token->type == SKIN_TOKEN_PRESET_NAME)
            stations_name(n, buf, buf_size);
        else if (token->type == SKIN_TOKEN_PRESET_FREQ)
            tenths(stations_freq(n), buf, buf_size);
        else
            snprintf(buf, buf_size, "%d", n + 1);
        return buf;
    case SKIN_TOKEN_PRESET_COUNT:
        return number(stations_count(), buf, buf_size, intval);
    case SKIN_TOKEN_RDS_NAME:
        if (d->station < 0)
            return NULL;
        stations_name(d->station, buf, buf_size);
        return buf;
    case SKIN_TOKEN_RDS_TEXT:
        id3 = d->station >= 0 && stations_playing() == d->station
              ? audio_current_track() : NULL;
        if (id3 == NULL || id3->title == NULL)
            return NULL;
        snprintf(buf, buf_size, "%s%s%s", id3->title,
                 id3->artist ? " - " : "", id3->artist ? id3->artist : "");
        return buf;
    default:
        return NULL;
    }
}

bool radio_skin_bar(int type, unsigned long *length, unsigned long *end)
{
    const struct radio_dial *d = radio_tuner_dial();

    if (d == NULL)
        return false;
    if (type == SKIN_TOKEN_TUNER_RSSI_BAR)
    {
        *length = 1000;
        *end = d->signal;
    }
    else
    {
        *length = STATION_FREQ_HI - STATION_FREQ_LO;
        *end = d->freq - STATION_FREQ_LO;
    }
    return true;
}

/* The %xl image a %tP names, ready to draw, or NULL */
static struct gui_img *find_image(struct wps_data *data, const char *label)
{
    struct gui_img *img;

    if (label == NULL)
        return NULL;
    img = skin_find_item(label, SKIN_FIND_IMAGE, data);
    if (img == NULL || !img->loaded)
        return NULL;
    img->bm.data = core_get_data(img->buflib_handle);
    return img;
}

/* A ruler's pixels from the band's end to frequency f: from the low end
 * across, from the high end down */
static int along(const struct station_marks *marks, int f)
{
    return (marks->vertical ? STATION_FREQ_HI - f : f - STATION_FREQ_LO)
           * marks->ruler / 10;
}

/* A ruler's scale: the band at its pixels per MHz, from half a box before
 * its first end to half a box past its other, so either end can reach the
 * needle. The box's window of it, under the marks. */
static void draw_scale(struct screen *display, struct gui_img *scale,
                       const struct station_marks *marks, int freq, int len)
{
    int from = along(marks, freq);
    int size = (marks->vertical ? scale->subimage_height : scale->bm.width)
               - from;

    size = MIN(size, len);
    if (size <= 0)
        return;
    if (marks->vertical)
        display->bmp_part(&scale->bm, 0, from, marks->x, marks->y,
                          MIN(scale->bm.width, marks->width), size);
    else
        display->bmp_part(&scale->bm, from, 0, marks->x, marks->y,
                          size, MIN(scale->subimage_height, marks->height));
}

void radio_skin_marks(struct gui_wps *gwps, struct wps_data *data,
                      const struct station_marks *marks)
{
    const struct radio_dial *d = radio_tuner_dial();
    struct screen *display = gwps->display;
    char *buf = get_skin_buffer(data);
    struct gui_img *img, *scale;
    int len;

    if (d == NULL || marks->width < 1 || marks->height < 1)
        return;
    img = find_image(data, SKINOFFSETTOPTR(buf, marks->label));
    scale = NULL;
    if (marks->ruler)
        scale = find_image(data, SKINOFFSETTOPTR(buf, marks->scale));

    len = marks->vertical ? marks->height : marks->width;
    display->set_drawmode(DRMODE_SOLID);
    if (scale != NULL)
        draw_scale(display, scale, marks, d->freq, len);
    for (int i = 0; i < stations_count(); i++)
    {
        int f = stations_freq(i), pos;

        /* Along the box: a ruler's stretch of the band around the needle,
         * placed as its scale is, or the whole band. Vertical, the band runs
         * upwards, as a vertical %pb fills. */
        if (marks->ruler)
            pos = (len - 1) / 2 + along(marks, f) - along(marks, d->freq);
        else
        {
            pos = (f - STATION_FREQ_LO) * (len - 1)
                  / (STATION_FREQ_HI - STATION_FREQ_LO);
            if (marks->vertical)
                pos = len - 1 - pos;
        }

        /* An image is centred on the frequency; its second frame, if it
         * has one, marks the station tuned. A ruler cuts it at the box's
         * ends, where it scrolls out. */
        if (img != NULL)
        {
            int frame = i == d->station && img->num_subimages > 1
                        ? img->subimage_height : 0;
            int start = pos - (marks->vertical ? img->subimage_height
                                               : img->bm.width) / 2;
            int end = start + (marks->vertical ? img->subimage_height
                                               : img->bm.width);
            int cut = 0;

            if (marks->ruler)
            {
                cut = MAX(0, -start);
                end = MIN(end, len);
                if (start + cut >= end)
                    continue;
            }
            if (marks->vertical)
                display->bmp_part(&img->bm, 0, frame + cut,
                                  marks->x, marks->y + start + cut,
                                  img->bm.width, end - start - cut);
            else
                display->bmp_part(&img->bm, cut, frame,
                                  marks->x + start + cut, marks->y,
                                  end - start - cut, img->subimage_height);
        }
        else if (marks->ruler && (pos < 0 || pos >= len))
            continue;
        else if (marks->vertical)
            display->hline(marks->x, marks->x + marks->width - 1,
                           marks->y + pos);
        else
            display->vline(marks->x + pos, marks->y,
                           marks->y + marks->height - 1);
    }
}

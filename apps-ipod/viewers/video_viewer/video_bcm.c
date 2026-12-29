/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Copyright (C) 2026 prokopto-dev (the session's shape: ProkBox5g's
 * vpcore.c, whose push, post, restart and catch-up this follows)
 *
 * The 5G's video back end. ProkBox5g's image (/.rockbox/bcmvideo.bin)
 * decodes H.264 on the BCM2722 and shows each picture itself, so the
 * pictures never come back to the CPU: samples go into the chip's FIFO in
 * decode order up to 2 s ahead, and each one's FEED record goes out when
 * the audio clock reaches its time less the record-to-screen lead. The
 * pacing is ProkBox's vplay.c, the protocol their bcmvp.c; this file joins
 * them to the player's tables and to the host port (bcm-video.h).
 *
 * A session restart (CLOSE and OPEN, the image has no SEEK) drops what the
 * chip holds: a seek and a lost record end in one, and the samples from
 * the key are pushed again, the ones before the target decoded unshown.
 * A dropped GOP needs none: its tail's records go out marked to be passed
 * over (HP_FEED_DROP).
 *
 * Parts: the image, the FIFO, vplay's ops, the session, the public calls.
 ****************************************************************************/
#include <stdio.h>
#include <string.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "file.h"
#include "rbpaths.h"
#include "bcm-video.h"
#include "bcmvp.h"
#include "vplay.h"
#include "hostproto.h"
#include "video_bcm.h"
#include "video_log.h"
#include "video_format.h"
#include "avi_demux.h"
#include "screens/covers/carousel_bcm.h"

#define VB_IMAGE        ROCKBOX_DIR "/bcmvideo.bin"
/* the same image with an MPEG-4 Part 2 decoder in the H.264 one's place */
#define VB_IMAGE_MP4V   ROCKBOX_DIR "/bcmvideo-mp4v.bin"
#define VB_IMAGE_MAX    0x80000     /* the image region ends at 0x7FFFF */
#define VB_PIECE        2048        /* bytes per write into the FIFO */
#define VB_LEAD_US      35000       /* record to screen at 320x240 */
#define VB_LEAD_BIG_US  70000       /* at 640x480 */
#define VB_WORK_GUESS_US 12000      /* a picture's decode until STATUS says */
#define VB_CATCHUP_MAX_US 1000000
/* The audio this far past a picture sent and the screen not changed since:
 * the chip hung */
#define VB_STILL_US     3000000
#define VB_PARAMS_MAX   (MP4V_MAX_CODECDATA + 16)
#define VB_HOST_FB      0xE0000     /* the image's host frame, 320 wide */
#define VB_PANEL_W      320
#define VB_INFO_WARM    0x0800      /* bcm_video_info(): started warm */
/* The chip can read its SDRAM without what the port has just written there
 * (ProkBox5g's docs/bcm2722-reference/quirks.md, 47), so a packet's record
 * waits this many ticks, and for this much written behind it or this long */
#define VB_LAND_TICKS   2
#define VB_LAND_BYTES   32768
#define VB_LAND_LONG_TICKS (HZ/2)

static struct
{
    const struct video_bcm_source *src;
    struct bvp bvp;
    struct vp eng;
    struct vp_ops ops;
    struct vp_status st;
    struct vp_key *keys;
    uint32_t nkeys, nsamples, width, height;
    uint8_t *image;
    uint32_t image_size;
    uint8_t params[VB_PARAMS_MAX];  /* SPS and PPS as Annex B, or the
                                       MPEG-4 VOL header as it is */
    bool mpeg4;                     /* MPEG-4 Part 2: samples go as they
                                       are, start codes and all */
    bool reorder;                   /* B-VOPs: a sample shows the picture
                                       of the slot before its own */
    uint32_t last_i;                /* the sample op_sample() last read */
    bool unpacking;                 /* an AVI's packed B-frames */
    struct avi_unpack unpack;
    int64_t last_pts;
    bool have_last;
    uint32_t params_len;
    uint8_t stage[VB_PIECE + 4] __attribute__((aligned(4)));
    uint32_t stage_n;
    int status_tag;
    int64_t status_audio_us;    /* the audio clock as the STATUS went out */
    uint32_t shown_seen;
    int64_t audio_us, work_avg_us;
    bool fresh;                 /* opened just now: a restart drops nothing */
    bool resync;                /* lost our place: seek to the audio */
    bool failed, open;
    const uint16_t *ovl;        /* the OSD strip, or NULL */
    uint32_t ovl_top, ovl_rows;
    /* the chip's clock against ours: the smallest difference seen
     * between our clock and the chip's at a reply, so a picture's time on
     * the chip is a time on ours (STATUS words 16 and 17) */
    uint32_t clk_off;
    bool clk_known;
    uint32_t logged_shown, logged_skipped;  /* the Video log's counts */
    /* the first picture sent to be shown since the screen last changed */
    bool pending;
    int64_t pending_pts_us;
    uint32_t recoveries;
    /* bytes pushed into the FIFO, and each packet's push by sample */
    uint32_t written;
    struct { uint32_t i, end; long at; } land[BVP_MAX_PKTS];
} vb;

/* ---- The host port, for bcmvp ---------------------------------------- */

static uint32_t vb_now_us(void)
{
    return USEC_TIMER;
}

static void vb_yield(void)
{
    yield();
}

static const struct bvp_port vb_port =
{
    .rd = bcm_video_rd,
    .wr = bcm_video_wr,
    .wr_block = bcm_video_wr_block,
    .now_us = vb_now_us,
    .yield = vb_yield,
};

/* ---- The image -------------------------------------------------------- */

static int vb_load_image(uint8_t *buf, size_t size)
{
    int fd = open(vb.mpeg4 ? VB_IMAGE_MP4V : VB_IMAGE, O_RDONLY);
    off_t n;

    if (fd < 0)
        return -1;
    n = ffilesize(fd);
    if (n < 0x200 || n > VB_IMAGE_MAX || (n & 3) || (size_t)n > size ||
        read(fd, buf, n) != n)
    {
        close(fd);
        return -1;
    }
    close(fd);
    vb.image = buf;
    vb.image_size = n;
    return 0;
}

/* The avcC's parameter sets, each behind a start code */
static void vb_params(const struct mp4v_demux_res *demux)
{
    const uint8_t *c = demux->codecdata;
    uint32_t n = demux->codecdata_len, pos = 5, sets, len;

    vb.params_len = 0;
    if (vb.mpeg4)
    {
        if (n <= VB_PARAMS_MAX)
        {
            memcpy(vb.params, c, n);
            vb.params_len = n;
        }
        return;
    }
    for (int kind = 0; kind < 2 && pos < n; kind++)
    {
        sets = c[pos++] & (kind ? 0xff : 0x1f);
        while (sets-- > 0 && pos + 2 <= n)
        {
            len = c[pos] << 8 | c[pos + 1];
            pos += 2;
            if (pos + len > n || vb.params_len + 4 + len > VB_PARAMS_MAX)
                return;
            memcpy(vb.params + vb.params_len, "\0\0\0\1", 4);
            memcpy(vb.params + vb.params_len + 4, c + pos, len);
            vb.params_len += 4 + len;
            pos += len;
        }
    }
}

/* ---- The FIFO ---------------------------------------------------------- */

/* Pieces go out whole words at a time; the last of a packet is padded */
static int vb_flush(bool last)
{
    uint32_t w = last ? vb.stage_n : vb.stage_n & ~3u;

    if (w && bvp_pkt_write(&vb.bvp, vb.stage, w))
        return -1;
    memmove(vb.stage, vb.stage + w, vb.stage_n - w);
    vb.stage_n -= w;
    return 0;
}

static int vb_put(const uint8_t *p, uint32_t n)
{
    while (n)
    {
        uint32_t k = MIN(n, VB_PIECE + 4 - vb.stage_n);

        memcpy(vb.stage + vb.stage_n, p, k);
        vb.stage_n += k;
        p += k;
        n -= k;
        if (vb.stage_n >= VB_PIECE && vb_flush(false))
            return -1;
    }
    return 0;
}

/* One sample as Annex B: each 4-byte length becomes a start code. The
 * read cache is left as it was: a restart pushes the sample again. */
static int vb_put_sample(const uint8_t *p, uint32_t size)
{
    uint32_t pos = 0, nal;

    if (vb.mpeg4)
        return vb_put(p, size);
    while (pos + 4 <= size)
    {
        nal = (uint32_t)p[pos] << 24 | p[pos + 1] << 16 | p[pos + 2] << 8 |
              p[pos + 3];
        if (nal > size - pos - 4)
            return -1;
        if (vb_put((const uint8_t *)"\0\0\0\1", 4) ||
            vb_put(p + pos + 4, nal))
            return -1;
        pos += 4 + nal;
    }
    return pos == size ? 0 : -1;
}

static const uint8_t *vb_unpack_read(void *ctx, uint32_t offset,
                                     uint32_t size)
{
    (void)ctx;
    return vb.src->read(vb.src->ctx, offset, size);
}

/* Sample i into the FIFO. Pushes come in order, so an AVI's packed
 * B-frames are split here; every other look at a sample sees its chunk. */
static int vb_push(uint32_t i, bool params)
{
    uint32_t offset, size;
    int64_t pts;
    bool key;
    const uint8_t *p;
    int rc;

    if (vb.src->sample(vb.src->ctx, i, &offset, &size, &pts, &key) < 0 ||
        (vb.unpacking &&
         avi_unpack(&vb.unpack, i, &offset, &size, vb_unpack_read,
                    NULL) < 0) ||
        !(p = vb.src->read(vb.src->ctx, offset, size)))
        return -1;
    rc = bvp_pkt_begin(&vb.bvp, size + (params ? vb.params_len : 0));
    if (rc == BVP_AGAIN)
        return VP_AGAIN;
    if (rc)
        return -1;
    vb.stage_n = 0;
    if ((params && vb_put(vb.params, vb.params_len)) ||
        vb_put_sample(p, size) || vb_flush(true))
    {
        bvp_pkt_abort(&vb.bvp);
        return -1;
    }
    bvp_pkt_end(&vb.bvp);
    vb.written += size + (params ? vb.params_len : 0);
    vb.land[i % BVP_MAX_PKTS].i = i;
    vb.land[i % BVP_MAX_PKTS].end = vb.written;
    vb.land[i % BVP_MAX_PKTS].at = current_tick;
    return 0;
}

/* ---- The overlay ------------------------------------------------------ */

/* The strip into the host frame and over the picture, or the overlay off.
 * An OPEN clears it, so every new session puts it back. */
static int vb_overlay_apply(void)
{
    if (!vb.ovl)
        return bvp_overlay(&vb.bvp, 0, 0, 0, 0);
    if (bcm_video_wr_block(VB_HOST_FB + 2 * vb.ovl_top * VB_PANEL_W, vb.ovl,
                           vb.ovl_rows * VB_PANEL_W) < 0)
        return -1;
    return bvp_overlay(&vb.bvp, 0, vb.ovl_top, VB_PANEL_W, vb.ovl_rows);
}

/* ---- vplay's ops ------------------------------------------------------- */

/* With B-VOPs the image holds each reference until the next one, so a
 * sample's record shows the picture of the slot before it: vplay is
 * given that slot's time, and posts, drops and syncs by it */
static int op_sample(void *ctx, uint32_t i, struct vp_sample *s)
{
    uint32_t offset, size;
    int64_t prev = 0;
    bool key;

    (void)ctx;
    if (vb.reorder && i > 0)
    {
        if (vb.have_last && vb.last_i == i - 1)
            prev = vb.last_pts;
        else if (vb.src->sample(vb.src->ctx, i - 1, &offset, &size, &prev,
                                &key) < 0)
            return -1;
    }
    if (vb.src->sample(vb.src->ctx, i, &offset, &s->size, &s->pts_us,
                       &s->key) < 0)
        return -1;
    vb.last_i = i;
    vb.last_pts = s->pts_us;
    vb.have_last = true;
    if (vb.reorder && i > 0)
        s->pts_us = prev;
    return 0;
}

static int op_push(void *ctx, uint32_t i, bool params)
{
    (void)ctx;
    return vb_push(i, params);
}

static bool op_landed(void *ctx, uint32_t i)
{
    long age;

    (void)ctx;
    if (vb.land[i % BVP_MAX_PKTS].i != i)
        return true;
    age = current_tick - vb.land[i % BVP_MAX_PKTS].at;
    return age >= VB_LAND_TICKS &&
           (age >= VB_LAND_LONG_TICKS ||
            vb.written - vb.land[i % BVP_MAX_PKTS].end >= VB_LAND_BYTES);
}

static int vb_open_session(void)
{
    /* pictures whose frames are in SDRAM (above 320x240) decoded in SRAM,
     * the reference's rows around the decoding row in SRAM, and each
     * packet staged in SRAM: what makes 640x480 keep up */
    uint32_t mode = HP_MODE_FIT | HP_OPEN_OWN_DISPLAY | HP_OPEN_FAST_CLOCK |
                    HP_OPEN_SRAM_WORK | HP_OPEN_REFWIN | HP_OPEN_STAGE;
    int rc;

    vb.bvp.codec = vb.mpeg4 ? HP_CODEC_MPEG4 : HP_CODEC_H264;
    if (vb.mpeg4 && video_mpeg4_half(vb.width, vb.height))
        mode |= HP_OPEN_HALF;
    if (vb.reorder)
        mode |= HP_OPEN_BVOPS;
    rc = bvp_open(&vb.bvp, vb.width, vb.height, mode);
    /* the chip's SDRAM would not come up at 150 MHz: at 27 */
    if (rc == HP_E_NOMEM)
        rc = bvp_open(&vb.bvp, vb.width, vb.height,
                      mode & ~HP_OPEN_FAST_CLOCK);
    vb.status_tag = 0;
    vb.st.in_flight = 0;
    vb.clk_known = false;
    if (rc == HP_OK && vb.ovl)
        vb_overlay_apply();
    return rc;
}

static int vb_restart_session(void)
{
    bvp_close(&vb.bvp, 0);
    return vb_open_session() == HP_OK ? 0 : -1;
}

static void op_restart(void *ctx)
{
    (void)ctx;
    if (vb.fresh)
    {
        vb.fresh = false;
        return;
    }
    if (vb_restart_session())
        vb.resync = true;
}

static void op_post(void *ctx, uint32_t i, int64_t pts_us, bool show)
{
    uint32_t offset, size, flags = 0;
    int64_t pts;
    bool key;

    (void)ctx;
    if (vb.resync)
        return;
    if (vb.src->sample(vb.src->ctx, i, &offset, &size, &pts, &key) == 0 &&
        key)
        flags |= HP_FEED_KEY;
    if (i + 1 == vb.nsamples)
        flags |= HP_FEED_EOS;
    if (!show)
        flags |= HP_FEED_HIDE;
    else if (!vb.pending)
    {
        vb.pending = true;
        vb.pending_pts_us = pts_us;
    }
    /* a full ring or a lost packet: start again where the audio is */
    if (bvp_feed(&vb.bvp, pts_us, flags))
        vb.resync = true;
}

/* A dropped GOP's tail: its record goes out in its place, marked so the
 * chip passes over the packet without decoding it */
static void op_skip(void *ctx, uint32_t i)
{
    uint32_t offset, size, flags = HP_FEED_DROP;
    int64_t pts;
    bool key;

    (void)ctx;
    if (vb.resync)
        return;
    if (vb.src->sample(vb.src->ctx, i, &offset, &size, &pts, &key) < 0)
        pts = 0;
    if (i + 1 == vb.nsamples)
        flags |= HP_FEED_EOS;
    if (bvp_feed(&vb.bvp, pts, flags))
        vb.resync = true;
}

/* How far past target_us to aim so that the pictures from its key on
 * are decoded by the time the audio gets there */
static int64_t vb_catchup_us(int64_t target_us)
{
    int64_t per = vb.work_avg_us ? vb.work_avg_us : VB_WORK_GUESS_US;
    int64_t fr = vb.eng.frame_us ? vb.eng.frame_us : 33333, from;
    uint32_t k = vp_key_before(vb.keys, vb.nkeys, target_us);

    if (vb.eng.paused || k >= vb.nkeys)
        return 0;
    from = vb.keys[k].pts_us;
    if (from >= target_us)
        return 0;
    if (4 * per >= 3 * fr)
        return VB_CATCHUP_MAX_US;
    return MIN((target_us - from) * per / (fr - per), VB_CATCHUP_MAX_US);
}

/* ---- The session ------------------------------------------------------- */

/* Replies and events, the picture on screen, and the next STATUS */
static int vb_status(void)
{
    uint32_t r[BVP_REPLY_WORDS], n, now;
    int rc;

    if (bvp_poll(&vb.bvp) < 0)
        return -1;
    if (vb.status_tag)
    {
        rc = bvp_take(&vb.bvp, vb.status_tag, r, BVP_REPLY_WORDS, &n);
        if (rc != BVP_AGAIN)
        {
            vb.status_tag = 0;
            now = USEC_TIMER;
            if (rc == HP_OK && n >= 18)
            {
                uint32_t off = now - r[16];

                /* creeping up 1 us a reply follows the crystals' drift */
                if (!vb.clk_known || (int32_t)(off - vb.clk_off) < 0)
                    vb.clk_off = off;
                else
                    vb.clk_off++;
                vb.clk_known = true;
            }
            if (rc == HP_OK && n >= 13 && r[7] != vb.shown_seen)
            {
                vb.shown_seen = r[7];
                vb.pending = false;
                video_log_first_picture();
                if (n >= 16)
                    video_log_max(VIDEO_LOG_DECODE, r[13] / 1000);
                if (n >= 16 && r[13])
                    vb.work_avg_us = vb.work_avg_us ?
                        (7 * vb.work_avg_us + r[13]) / 8 : r[13];
                vb.st.shown_valid = true;
                vb.st.shown_pts_us = (int64_t)((uint64_t)r[12] << 32 | r[11]);
                /* when it went up, on the chip's clock: neither this
                 * thread's stalls nor the chip's wait to answer count */
                if (n >= 18)
                {
                    int32_t age = (int32_t)(now - (r[17] + vb.clk_off));

                    vb.st.shown_at_us = vb.audio_us - (age > 0 ? age : 0);
                }
                else
                    vb.st.shown_at_us = vb.status_audio_us;
            }
        }
    }
    if (bvp_refresh(&vb.bvp))
        return -1;
    vb.st.in_flight = vb.bvp.in_flight;
    if (!vb.status_tag && vb.bvp.session)
    {
        vb.status_audio_us = vb.audio_us;
        if (bvp_send(&vb.bvp, HP_OP_STATUS, &vb.bvp.session, 1,
                     &vb.status_tag) != 0)
            vb.status_tag = 0;
    }
    return 0;
}

/* ---- The public calls -------------------------------------------------- */

size_t video_bcm_buf_size(uint32_t nkeys)
{
    return VB_IMAGE_MAX + ALIGN_UP((size_t)nkeys * sizeof(struct vp_key), 4);
}

int video_bcm_open(const struct video_bcm_source *src,
                   const struct mp4v_demux_res *demux, uint32_t nsamples,
                   void *buf, size_t size, const char **why)
{
    uint8_t *p = (uint8_t *)ALIGN_UP((uintptr_t)buf, 4);
    uint32_t i, offset, sz;
    int64_t pts = 0;
    bool key;

    memset(&vb, 0, sizeof(vb));
    vb.src = src;
    vb.nsamples = nsamples;
    vb.width = demux->width;
    vb.height = demux->height;
    /* lib/mp4v's image takes H.263 too, which has no VOL to send */
    vb.mpeg4 = video_codec(demux) != VIDEO_H264;
    vb.reorder = vb.mpeg4 && video_mpeg4_bvops(demux);
    vb.unpacking = demux->avi && vb.reorder;
    avi_unpack_init(&vb.unpack);
    vb_params(demux);

    /* the key table: vplay seeks by it, by the times op_sample() gives */
    vb.keys = (struct vp_key *)(p + VB_IMAGE_MAX);
    for (i = 0; i < nsamples; i++)
    {
        int64_t own;

        if (src->sample(src->ctx, i, &offset, &sz, &own, &key) < 0)
            break;
        if (!vb.reorder || i == 0)
            pts = own;
        if (key && (uint8_t *)(vb.keys + vb.nkeys + 1) <=
                   (uint8_t *)buf + size)
        {
            vb.keys[vb.nkeys].index = i;
            vb.keys[vb.nkeys].pts_us = pts;
            vb.nkeys++;
        }
        pts = own;
    }
    *why = "Video index unreadable";
    if (vb.nkeys == 0)
        return -1;
    *why = "Video decoder missing";
    if (vb_load_image(p, VB_IMAGE_MAX) < 0)
        return -1;
    *why = bcm_video_after_tv() ? "Restart to play video after TV Out"
                                : "Display busy";
    if (bcm_video_take() < 0)
        return -1;
    vb.open = true;
    *why = "Video decoder did not start";
    if (bcm_video_boot_warm(vb.image, vb.image_size) < 0 ||
        bvp_attach(&vb.bvp, &vb_port) != 0 ||
        bvp_hello(&vb.bvp) != HP_OK ||
        !(vb.bvp.caps & (vb.mpeg4 ? HP_CAP_MPEG4_SP : HP_CAP_H264_BP)) ||
        vb_open_session() != HP_OK)
    {
        video_bcm_close();
        return -1;
    }
    vb.ops.ctx = &vb;
    vb.ops.sample = op_sample;
    vb.ops.push = op_push;
    vb.ops.post = op_post;
    vb.ops.skip = op_skip;
    vb.ops.restart = op_restart;
    vb.ops.landed = op_landed;
    vb.fresh = true;
    *why = NULL;
    return 0;
}

void video_bcm_start(int64_t audio_us)
{
    vb.pending = false;
    vp_open(&vb.eng, &vb.ops, vb.nsamples, vb.keys, vb.nkeys,
            vb.width > 320 ? VB_LEAD_BIG_US : VB_LEAD_US);
    vb.audio_us = audio_us;
    vp_seek(&vb.eng, audio_us + vb_catchup_us(audio_us));
}

bool video_bcm_tick(int64_t audio_us)
{
    bool more;

    if (vb.failed)
        return false;
    vb.audio_us = audio_us;
    if (vb_status() < 0 || !bvp_alive(&vb.bvp))
    {
        vb.failed = true;
        return false;
    }
    if (vb.resync)
    {
        vb.resync = false;
        vb.fresh = false;
        vp_seek(&vb.eng, audio_us + vb_catchup_us(audio_us));
    }
    more = vp_tick(&vb.eng, audio_us, &vb.st) || vb.resync;
    /* a sample that cannot be read or pushed ends the pictures early: a
     * failure, not the end */
    if (!more && vb.eng.posted < vb.nsamples)
    {
        vb.failed = true;
        return false;
    }
    /* a picture sent, the audio 3 s past it and the screen not changed:
     * the chip hung. A long still's next picture is sent as it falls due. */
    if (vb.pending && !vb.eng.paused &&
        audio_us - vb.pending_pts_us > VB_STILL_US)
    {
        vb.failed = true;
        return false;
    }
    /* for the Video log: what this tick posted and skipped, the lead, and
     * how late the picture on screen is */
    video_log_shown(vb.eng.stats.shown_posts - vb.logged_shown);
    video_log_dropped(vb.eng.stats.skipped - vb.logged_skipped);
    vb.logged_shown = vb.eng.stats.shown_posts;
    vb.logged_skipped = vb.eng.stats.skipped;
    video_log_max(VIDEO_LOG_LEAD, vb.eng.lead_us / 1000);
    if (vb.st.shown_valid && vb.st.shown_at_us > vb.st.shown_pts_us)
        video_log_max(VIDEO_LOG_LATE,
                      (vb.st.shown_at_us - vb.st.shown_pts_us) / 1000);
    return more;
}

bool video_bcm_shown(void)
{
    return vb.st.shown_valid;
}

bool video_bcm_failed(void)
{
    return vb.failed;
}

void video_bcm_pause(bool paused)
{
    vp_pause(&vb.eng, paused);
}

void video_bcm_seek(int64_t target_us)
{
    vb.fresh = false;
    vb.pending = false;
    vb.st.shown_valid = false;      /* the old picture's, for the log */
    vp_seek(&vb.eng, target_us + vb_catchup_us(target_us));
}

int video_bcm_recover(int64_t audio_us)
{
    /* no CLOSE: a hung chip would not answer it, and the boot stops
     * whatever runs */
    vb.recoveries++;
    if (bcm_video_boot(vb.image, vb.image_size) < 0 ||
        bvp_attach(&vb.bvp, &vb_port) != 0 || bvp_hello(&vb.bvp) != HP_OK ||
        vb_open_session() != HP_OK)
        return -1;
    vb.failed = false;
    vb.fresh = true;
    vb.resync = false;
    vb.audio_us = audio_us;
    vb.pending = false;
    vb.st.shown_valid = false;      /* the old session's, for the log */
    vp_seek(&vb.eng, audio_us + vb_catchup_us(audio_us));
    return 0;
}

void video_bcm_overlay(const uint16_t *strip, uint32_t top, uint32_t rows)
{
    if (!strip && !vb.ovl)
        return;
    vb.ovl = strip;
    vb.ovl_top = top;
    vb.ovl_rows = rows;
    /* between sessions: the next one shows it */
    if (vb.bvp.session)
        vb_overlay_apply();
}

void video_bcm_summary(char *buf, size_t size)
{
    const struct vp_stats *t = &vb.eng.stats;

    snprintf(buf, size, "shown %lu, skipped %lu in %lu groups, restarts %lu, "
             "recovered %lu, decode %ld ms on average, lead %ld ms",
             (unsigned long)t->shown_posts, (unsigned long)t->skipped,
             (unsigned long)t->dropped_gops, (unsigned long)t->restarts,
             (unsigned long)vb.recoveries, (long)(vb.work_avg_us / 1000),
             (long)(vb.eng.lead_us / 1000));
}

void video_bcm_close(void)
{
    if (!vb.open)
        return;
    if (vb.bvp.session)
        bvp_close(&vb.bvp, 0);
    carousel_bcm_after_video();
    vb.open = false;
}

bool video_bcm_started_warm(void)
{
    return (bcm_video_info() & VB_INFO_WARM) != 0;
}

bool video_bcm_ends_warm(void)
{
    return carousel_bcm_can_take_over();
}

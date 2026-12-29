/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The one check of what plays. Each limit is the narrower of the two
 * players' decoders: today the 6G's VPU-B driver for every one of them,
 * since the 5G's decoder takes all it does. A limit is widened here only
 * once both players can play past it.
 *
 * Read from the avcC before playback starts: the first SPS and the first
 * PPS. What a slice header may still ask for (more references than the
 * default, long-term references) is the decoders' to refuse mid-play.
 *
 * Parts: the bit reader, the SPS and PPS, the check.
 ****************************************************************************/
#include <stdint.h>
#include <stddef.h>
#include "config.h"
#include "system.h"
#include "video_format.h"
#include "mp4v.h"

/* Apple's own limit on both players */
#define VF_MAX_WIDTH    640
#define VF_MAX_HEIGHT   480
#define VF_MAX_LEVEL    30      /* level 3.0 */
#define VF_MAX_REFS     2

/* MPEG-4 Part 2, the same sizes on both players: the 6G's hardware decodes
 * every picture whole, and lib/mp4v (the 5G's BCM2722, the simulator)
 * decodes one larger than the screen at half size (video_mpeg4_half()) */
#define VF_MPEG4_MAX_WIDTH  640
#define VF_MPEG4_MAX_HEIGHT 480
#define VF_MPEG4_FULL_WIDTH  320
#define VF_MPEG4_FULL_HEIGHT 240

/* An exp-Golomb reader over a NAL unit's payload that drops the
 * emulation prevention bytes (00 00 03) as it goes */
struct vf_bits
{
    const uint8_t *p;
    uint32_t len, pos, bit, zeros;
    bool error;
};

static int vf_bit(struct vf_bits *b)
{
    int v;

    if (b->bit == 0)
    {
        if (b->pos >= b->len)
        {
            b->error = true;
            return 0;
        }
        if (b->zeros >= 2 && b->p[b->pos] == 3)
        {
            b->zeros = 0;
            if (++b->pos >= b->len)
            {
                b->error = true;
                return 0;
            }
        }
        b->zeros = b->p[b->pos] ? 0 : b->zeros + 1;
    }
    v = (b->p[b->pos] >> (7 - b->bit)) & 1;
    if (++b->bit == 8)
    {
        b->bit = 0;
        b->pos++;
    }
    return v;
}

static uint32_t vf_u(struct vf_bits *b, int n)
{
    uint32_t v = 0;

    while (n-- > 0)
        v = v << 1 | vf_bit(b);
    return v;
}

static uint32_t vf_ue(struct vf_bits *b)
{
    int lz = 0;

    while (!vf_bit(b) && !b->error)
        if (++lz > 31)
        {
            b->error = true;
            return 0;
        }
    return ((1u << lz) - 1) + vf_u(b, lz);
}

static int32_t vf_se(struct vf_bits *b)
{
    uint32_t v = vf_ue(b);

    return (v & 1) ? (int32_t)((v + 1) / 2) : -(int32_t)(v / 2);
}

static void vf_init(struct vf_bits *b, const uint8_t *nal, uint32_t len)
{
    b->p = nal + 1;     /* past the NAL header */
    b->len = len > 0 ? len - 1 : 0;
    b->pos = b->bit = b->zeros = 0;
    b->error = len == 0;
}

static const char *vf_sps(const uint8_t *nal, uint32_t len)
{
    struct vf_bits b;
    uint32_t profile, level, poc, refs, w, h;

    vf_init(&b, nal, len);
    profile = vf_u(&b, 8);
    vf_u(&b, 8);                /* constraint flags */
    level = vf_u(&b, 8);
    vf_ue(&b);                  /* seq_parameter_set_id */
    if (profile != 66)
        return "Need H.264 Baseline";
    if (level > VF_MAX_LEVEL)
        return "Need H.264 level 3.0 or lower";
    if (vf_ue(&b) > 12)         /* log2_max_frame_num_minus4 */
        return "Unsupported H.264 stream";
    poc = vf_ue(&b);
    if (poc == 0)
    {
        if (vf_ue(&b) > 12)     /* log2_max_pic_order_cnt_lsb_minus4 */
            return "Unsupported H.264 stream";
    }
    else if (poc != 2)
        return "Unsupported H.264 stream";
    refs = vf_ue(&b);
    if (refs > VF_MAX_REFS)
        return "Need 2 reference frames or fewer";
    if (vf_u(&b, 1))            /* gaps_in_frame_num_value_allowed_flag */
        return "Unsupported H.264 stream";
    w = (vf_ue(&b) + 1) * 16;
    h = (vf_ue(&b) + 1) * 16;
    if (!vf_u(&b, 1))           /* frame_mbs_only_flag */
        return "Interlaced video is not supported";
    if (b.error)
        return "Unreadable H.264 stream";
    if (w > VF_MAX_WIDTH || h > VF_MAX_HEIGHT)
        return "Video larger than 640x480";
    return NULL;
}

static const char *vf_pps(const uint8_t *nal, uint32_t len)
{
    struct vf_bits b;
    int32_t qp, chroma;
    bool cabac, weighted;
    uint32_t groups, refs;

    vf_init(&b, nal, len);
    vf_ue(&b);                  /* pic_parameter_set_id */
    vf_ue(&b);                  /* seq_parameter_set_id */
    cabac = vf_u(&b, 1);
    vf_u(&b, 1);                /* bottom_field_pic_order_in_frame_present */
    groups = vf_ue(&b);
    if (groups != 0)
        return "Unsupported H.264 stream";
    refs = vf_ue(&b);           /* num_ref_idx_l0_default_active_minus1 */
    vf_ue(&b);                  /* num_ref_idx_l1_default_active_minus1 */
    weighted = vf_u(&b, 1) | vf_u(&b, 2);
    qp = vf_se(&b);             /* pic_init_qp_minus26 */
    vf_se(&b);                  /* pic_init_qs_minus26 */
    chroma = vf_se(&b);
    if (b.error)
        return "Unreadable H.264 stream";
    if (cabac)
        return "Need H.264 Baseline";
    if (refs != 0)
        return "Need 1 reference frame";
    if (weighted || qp < -26 || qp > 25 || chroma < -12 || chroma > 12)
        return "Unsupported H.264 stream";
    return NULL;
}

/* MPEG-4 Part 2: the VOL header in the esds, as the decoder reads it */
static bool vf_mpeg4(const struct mp4v_demux_res *demux, const char **why)
{
    int w, h;

    *why = "Need MPEG-4 without quarter-pel or GMC";
    if (mp4v_probe(demux->codecdata, demux->codecdata_len, &w, &h,
                   NULL) != 0)
        return false;
    /* the track's own size sizes every decoder, so it is held to the cap
     * as well, and the picture to it */
    *why = "MPEG-4 video larger than 640x480";
    return demux->width > 0 && demux->height > 0 &&
           demux->width <= VF_MPEG4_MAX_WIDTH &&
           demux->height <= VF_MPEG4_MAX_HEIGHT &&
           w <= demux->width && h <= demux->height;
}

/* H.263, MPEG-4's short header: its picture sizes are fixed, so the
 * track's must be one of them inside the cap */
static bool vf_h263(const struct mp4v_demux_res *demux, const char **why)
{
    *why = "Need H.263 at 352x288 or smaller";
    return (demux->width == 128 && demux->height == 96) ||
           (demux->width == 176 && demux->height == 144) ||
           (demux->width == 352 && demux->height == 288);
}

static bool is_h263(const struct mp4v_demux_res *demux)
{
    return demux->format == MAKEFOURCC('s', '2', '6', '3') ||
           demux->format == MAKEFOURCC('h', '2', '6', '3');
}

/* MPEG-4 Part 2 with B-VOPs, MPEG quantisation or data partitioning is
 * a codec of its own: lib/mp4v decodes it, hardware MPEG-4 decoders do
 * not */
int video_codec(const struct mp4v_demux_res *demux)
{
    int w, h;
    unsigned tools = 0;

    if (is_h263(demux))
        return VIDEO_H263;
    if (demux->format != MAKEFOURCC('m', 'p', '4', 'v'))
        return VIDEO_H264;
    if (mp4v_probe(demux->codecdata, demux->codecdata_len, &w, &h,
                   &tools) == 0 && tools)
        return VIDEO_MPEG4_ASP;
    return VIDEO_MPEG4;
}

bool video_mpeg4_bvops(const struct mp4v_demux_res *demux)
{
    int w, h;
    unsigned tools = 0;

    return mp4v_probe(demux->codecdata, demux->codecdata_len, &w, &h,
                      &tools) == 0 && (tools & MP4V_TOOL_BVOP);
}

bool video_mpeg4_half(int width, int height)
{
    return width > VF_MPEG4_FULL_WIDTH || height > VF_MPEG4_FULL_HEIGHT;
}

bool video_format_supported(const struct mp4v_demux_res *demux,
                            const char **why)
{
    const uint8_t *c = demux->codecdata;
    uint32_t n = demux->codecdata_len, pos, len;
    const char *fault;

    if (demux->format == MAKEFOURCC('m', 'p', '4', 'v'))
        return vf_mpeg4(demux, why);
    if (is_h263(demux))
        return vf_h263(demux, why);
    *why = "Need H.264 Baseline";
    if (demux->format != MAKEFOURCC('a', 'v', 'c', '1') || n < 8 ||
        (c[5] & 0x1f) == 0)
        return false;
    /* the 5G's Annex B conversion takes 4-byte NAL lengths, as every
     * encoder writes */
    *why = "Unsupported H.264 stream";
    if (demux->nalu_len_size != 4)
        return false;
    *why = "Video larger than 640x480";
    if (demux->width == 0 || demux->height == 0 ||
        demux->width > VF_MAX_WIDTH || demux->height > VF_MAX_HEIGHT)
        return false;

    /* the first SPS, then the first PPS after all of them; each is a
     * 16-bit length and the NAL unit */
    len = c[6] << 8 | c[7];
    *why = "Unreadable H.264 stream";
    if (8 + len > n)
        return false;
    fault = vf_sps(c + 8, len);
    if (fault)
    {
        *why = fault;
        return false;
    }
    pos = 6;
    for (uint32_t i = c[5] & 0x1f; i > 0; i--)
    {
        if (pos + 2 > n)
            return false;
        pos += 2 + (c[pos] << 8 | c[pos + 1]);
    }
    if (pos + 3 > n || c[pos] == 0)
        return false;
    len = c[pos + 1] << 8 | c[pos + 2];
    pos += 3;
    if (pos + len > n)
        return false;
    fault = vf_pps(c + pos, len);
    if (fault)
    {
        *why = fault;
        return false;
    }
    *why = NULL;
    return true;
}

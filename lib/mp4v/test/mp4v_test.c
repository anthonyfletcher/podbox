/* Host test for lib/mp4v: decode an MPEG-4 Part 2 elementary stream
 * (FFmpeg's `-f m4v`) or a raw H.263 one (`-f h263`) and write every
 * picture as raw 4:2:0, to compare with
 * `ffmpeg -idct simple -i x.m4v -f rawvideo -pix_fmt yuv420p`.
 *
 *   mp4v_test in.m4v out.yuv [max_w max_h [half]]
 *
 * With half, the pictures are decoded at half size, to compare with the
 * same command given `-lowres 1` before its -i.
 *
 * Prints the pictures, the VOPs it skipped and the time per picture. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../mp4v.h"

int main(int argc, char **argv)
{
    FILE *f, *o;
    long len;
    uint8_t *data;
    int max_w = argc > 4 ? atoi(argv[3]) : 640;
    int max_h = argc > 4 ? atoi(argv[4]) : 480;
    int half = argc > 5 ? atoi(argv[5]) : 0;
    size_t size = mp4v_buf_size(max_w, max_h, half);
    void *buf = malloc(size);
    struct mp4v *d = mp4v_open(buf, size, max_w, max_h, half);
    int pics = 0, skipped = 0, errors = 0, start = 0, short_header;
    struct timespec t0, t1;
    double secs = 0;

    if (argc < 3 || !d)
    {
        fprintf(stderr, "usage: mp4v_test in.m4v out.yuv [max_w max_h [half]]\n");
        return 2;
    }
    f = fopen(argv[1], "rb");
    o = fopen(argv[2], "wb");
    if (!f || !o)
        return 2;
    fseek(f, 0, SEEK_END);
    len = ftell(f);
    fseek(f, 0, SEEK_SET);
    data = malloc(len + 8);
    if (fread(data, 1, len, f) != (size_t)len)
        return 2;
    memset(data + len, 0, 8);

    /* a raw H.263 stream (`-f h263`) starts with a short-header picture's
       start code, and a sample runs to the next one */
    short_header = len > 3 && !data[0] && !data[1] && (data[2] & 0xfc) == 0x80;
    if (short_header)
        mp4v_configure(d, data, 0);

    /* an MPEG-4 sample runs to the start code before the next VOP's
       headers */
    while (start < len)
    {
        int vop = short_header ? start : -1, end = len, ret;

        for (int i = start + (short_header ? 3 : 0); i + 3 < len; i++)
        {
            if (short_header)
            {
                if (!data[i] && !data[i + 1] && (data[i + 2] & 0xfc) == 0x80)
                {
                    end = i;
                    break;
                }
            }
            else if (!data[i] && !data[i + 1] && data[i + 2] == 1)
            {
                if (vop < 0 && data[i + 3] == 0xb6)
                    vop = i;
                else if (vop >= 0 && (data[i + 3] == 0xb6 ||
                                      data[i + 3] <= 0x2f ||
                                      data[i + 3] == 0xb0 ||
                                      data[i + 3] == 0xb3))
                {
                    end = i;
                    break;
                }
            }
        }
        if (vop < 0)
            break;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        ret = mp4v_decode(d, data + start, end - start);
        clock_gettime(CLOCK_MONOTONIC, &t1);
        secs += (t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) * 1e-9;
        if (ret == 1)
        {
            const uint8_t *y, *u, *v;
            int w, h, sy, sc;

            mp4v_frame(d, &y, &u, &v, &w, &h, &sy, &sc);
            for (int j = 0; j < h; j++)
                fwrite(y + j * sy, 1, w, o);
            for (int j = 0; j < (h + 1) / 2; j++)
                fwrite(u + j * sc, 1, (w + 1) / 2, o);
            for (int j = 0; j < (h + 1) / 2; j++)
                fwrite(v + j * sc, 1, (w + 1) / 2, o);
            pics++;
        }
        else if (ret == 0 || ret == MP4V_NO_PICTURE)
            skipped++;
        else
        {
            fprintf(stderr, "sample at %d: error %d\n", start, ret);
            errors++;
        }
        start = end;
    }
    /* with B-VOPs, the last reference is still held */
    while (mp4v_drain(d))
    {
        const uint8_t *y, *u, *v;
        int w, h, sy, sc;

        mp4v_frame(d, &y, &u, &v, &w, &h, &sy, &sc);
        for (int j = 0; j < h; j++)
            fwrite(y + j * sy, 1, w, o);
        for (int j = 0; j < (h + 1) / 2; j++)
            fwrite(u + j * sc, 1, (w + 1) / 2, o);
        for (int j = 0; j < (h + 1) / 2; j++)
            fwrite(v + j * sc, 1, (w + 1) / 2, o);
        pics++;
    }
    fclose(o);
    printf("%d pictures, %d skipped, %d errors, %.1f us a picture\n", pics,
           skipped, errors, pics ? secs * 1e6 / pics : 0);
    return errors ? 1 : 0;
}

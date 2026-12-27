/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The carousel bench's renderer on the host: the two check frames the chip
 * checksums, then a scroll as PPM frames.
 *
 *   cc -O2 -I<tree>/apps-ipod/screens/covers -o cfb_host host_test.c cfb.c
 *   ./cfb_host <flags> <check_ms> <click_ms> <out dir> [frames]
 *
 * Prints the checksums as CMD_CFB leaves them in CRC0 and CRC1, and the
 * cover pixels and slides of every frame written.
 ****************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include "cfb.h"

static uint32_t covers[CFB_COVERS * CFB_SLOT_BYTES / 4];
static uint16_t fb[CFB_W * CFB_H];

static void write_ppm(const char *path)
{
    FILE *f = fopen(path, "wb");
    int i;

    if (!f)
    {
        perror(path);
        exit(1);
    }
    fprintf(f, "P6\n%d %d\n255\n", CFB_W, CFB_H);
    for (i = 0; i < CFB_W * CFB_H; i++)
    {
        uint16_t p = fb[i];

        fputc((p >> 11) << 3 | (p >> 13), f);
        fputc(((p >> 5) & 63) << 2 | ((p >> 9) & 3), f);
        fputc((p & 31) << 3 | ((p >> 2) & 7), f);
    }
    fclose(f);
}

/* cfb_cmd.c check_frame() */
static void check_frame(unsigned check_ms, unsigned click_ms, int flags)
{
    struct cfb_stats st;
    unsigned t;

    cfb_rest(CFB_START);
    for (t = 0; click_ms && t <= check_ms; t += click_ms)
        cfb_click(1 + t * 1000);
    cfb_frame(1 + check_ms * 1000, fb, flags, &st);
}

int main(int argc, char **argv)
{
    int flags, check, click, frames = 0, n, y, h;
    unsigned next = 0;
    char path[512];
    struct cfb_stats st;

    if (argc < 5)
    {
        fprintf(stderr, "usage: %s flags check_ms click_ms dir [frames]\n",
                argv[0]);
        return 2;
    }
    flags = atoi(argv[1]);
    check = atoi(argv[2]);
    click = atoi(argv[3]);
    if (argc > 5)
        frames = atoi(argv[5]);

    cfb_init(covers, 22, 176, 12, 0);
    cfb_paint_static(fb);
    cfb_band(&y, &h);
    printf("band %d +%d\n", y, h);
    check_frame(0, 0, flags);
    printf("crc0 %08x\n", cfb_crc(fb));
    snprintf(path, sizeof path, "%s/rest.ppm", argv[4]);
    write_ppm(path);
    check_frame(check, click, flags);
    printf("crc1 %08x\n", cfb_crc(fb));
    snprintf(path, sizeof path, "%s/check.ppm", argv[4]);
    write_ppm(path);

    /* a scroll at 30 frames a second from rest */
    cfb_rest(CFB_START);
    for (n = 0; n < frames; n++)
    {
        unsigned now = 1 + n * 33333;

        while (click && now >= next)
        {
            cfb_click(next + 1);
            next += click * 1000;
        }
        cfb_frame(now, fb, flags, &st);
        printf("frame %d px %u slides %u\n", n, st.pixels, st.slides);
        snprintf(path, sizeof path, "%s/f%03d.ppm", argv[4], n);
        write_ppm(path);
    }
    return 0;
}

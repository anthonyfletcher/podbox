/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * h2_btfile: takes the HiFi Walker H2's Bluetooth file out of a dump of its
 * flash (flash.img, from the bootloader's Dump entire flash) and puts it in
 * .rockbox/bluetooth/ on the card. hw4's radio needs Broadcom's patch,
 * BCM4343A1_001.002.009.0122.0538.hcd; hw1-3's needs csr8811.psr, which also
 * carries the unit's own address. Neither can be shipped, so each owner
 * takes theirs from their own player.
 *
 * Run with no arguments from the card's .rockbox/tools/ (a double-click on
 * Windows), it finds flash.img at the card's root. Or:
 *     h2_btfile [flash.img [output folder]]
 *
 * The stock system is a UBIFS volume, "rootfs", inside a UBI image on the
 * flash. Rather than walk its index, every node of the volume is read and
 * the newest copy of each kept, as replaying the journal would: the stock
 * firmware rewrites csr8811.psr with the unit's address, which a last index
 * may not hold.
 *
 * Parts, in order:
 *   - helpers
 *   - LZO1X, the compression UBIFS uses
 *   - UBI: the image's volumes and their logical blocks
 *   - UBIFS: the files' nodes
 *   - writing the file: h2_btfile_extract(), which the PodBox Installer
 *     calls, built with H2_BTFILE_LIB and no main()
 *   - finding the card: main()
 ****************************************************************************/

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/stat.h>
#include "h2_btfile.h"
#ifdef _WIN32
#include <direct.h>
#define mkdir_p(p) _mkdir(p)
#define SEP '\\'
#else
#define mkdir_p(p) mkdir((p), 0755)
#define SEP '/'
#endif

/** helpers **/

static uint8_t *img;
static size_t img_len;

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}

static uint64_t be64(const uint8_t *p)
{
    return (uint64_t)be32(p) << 32 | be32(p + 4);
}

static uint32_t le32(const uint8_t *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint16_t le16(const uint8_t *p)
{
    return p[0] | p[1] << 8;
}

static uint64_t le64(const uint8_t *p)
{
    return le32(p) | (uint64_t)le32(p + 4) << 32;
}

/** LZO1X, the compression UBIFS uses **/

/* Decompress in[0..in_len) to out[0..*out_len); false on a bad stream */
static int lzo1x_decompress(const uint8_t *in, size_t in_len,
                            uint8_t *out, size_t *out_len)
{
    const uint8_t *ip = in, *ip_end = in + in_len;
    uint8_t *op = out, *op_end = out + *out_len;
    const uint8_t *m_pos;
    size_t t;

#define NEED_IP(n) do { \
        if ((size_t)(ip_end - ip) < (size_t)(n)) \
            return 0; \
    } while (0)
#define COPY_LIT(n) do { \
        if ((size_t)(ip_end - ip) < (size_t)(n) || \
            (size_t)(op_end - op) < (size_t)(n)) \
            return 0; \
        memcpy(op, ip, n); \
        op += (n); \
        ip += (n); \
    } while (0)
#define COPY_MATCH(n) do { \
        size_t c_ = (n); \
        if (m_pos < out || (size_t)(op_end - op) < c_) \
            return 0; \
        while (c_--) \
            *op++ = *m_pos++; \
    } while (0)

    NEED_IP(1);
    if (*ip > 17) {
        t = *ip++ - 17;
        if (t < 4)
            goto match_next;
        COPY_LIT(t);
        goto first_literal_run;
    }

    for (;;) {
        NEED_IP(1);
        t = *ip++;
        if (t >= 16)
            goto match;
        if (t == 0) {
            NEED_IP(1);
            while (*ip == 0) {
                t += 255;
                ip++;
                NEED_IP(1);
            }
            t += 15 + *ip++;
        }
        COPY_LIT(t + 3);
first_literal_run:
        NEED_IP(1);
        t = *ip++;
        if (t >= 16)
            goto match;
        NEED_IP(1);
        m_pos = op - (1 + 0x0800);
        m_pos -= t >> 2;
        m_pos -= *ip++ << 2;
        COPY_MATCH(3);
        goto match_done;

        for (;;) {
match:
            if (t >= 64) {
                NEED_IP(1);
                m_pos = op - 1;
                m_pos -= (t >> 2) & 7;
                m_pos -= *ip++ << 3;
                t = (t >> 5) - 1;
                COPY_MATCH(t + 2);
                goto match_done;
            } else if (t >= 32) {
                t &= 31;
                if (t == 0) {
                    NEED_IP(1);
                    while (*ip == 0) {
                        t += 255;
                        ip++;
                        NEED_IP(1);
                    }
                    t += 31 + *ip++;
                }
                NEED_IP(2);
                m_pos = op - 1;
                m_pos -= (ip[0] >> 2) + (ip[1] << 6);
                ip += 2;
            } else if (t >= 16) {
                m_pos = op;
                m_pos -= (t & 8) << 11;
                t &= 7;
                if (t == 0) {
                    NEED_IP(1);
                    while (*ip == 0) {
                        t += 255;
                        ip++;
                        NEED_IP(1);
                    }
                    t += 7 + *ip++;
                }
                NEED_IP(2);
                m_pos -= (ip[0] >> 2) + (ip[1] << 6);
                ip += 2;
                if (m_pos == op)
                    goto eof_found;
                m_pos -= 0x4000;
            } else {
                NEED_IP(1);
                m_pos = op - 1;
                m_pos -= t >> 2;
                m_pos -= *ip++ << 2;
                COPY_MATCH(2);
                goto match_done;
            }
            COPY_MATCH(t + 2);
match_done:
            t = ip[-2] & 3;
            if (t == 0)
                break;
match_next:
            COPY_LIT(t);
            NEED_IP(1);
            t = *ip++;
        }
    }

eof_found:
    *out_len = op - out;
    return 1;
#undef NEED_IP
#undef COPY_LIT
#undef COPY_MATCH
}

/** UBI: the image's volumes and their logical blocks **/

#define UBI_EC_MAGIC  0x55424923   /* "UBI#" */
#define UBI_VID_MAGIC 0x55424921   /* "UBI!" */
#define UBI_LAYOUT_VOL 0x7fffefff
#define MAX_LEBS 4096

static size_t peb_size;

struct leb {
    const uint8_t *data;    /* NULL if never written */
    size_t size;            /* its block's data, from its own header */
    uint64_t sqnum;
};

/* The PEB size: the smallest gap between two erase counter headers */
static int find_peb_size(void)
{
    size_t last = (size_t)-1;

    peb_size = 0;
    for (size_t off = 0; off + 64 <= img_len; off += 0x800) {
        if (be32(img + off) != UBI_EC_MAGIC)
            continue;
        if (last != (size_t)-1 && (!peb_size || off - last < peb_size))
            peb_size = off - last;
        last = off;
    }
    return peb_size != 0;
}

/* The logical blocks of volume vol_id in the UBI image image_seq, newest
 * copy of each; their count, or 0 */
static int volume_lebs(uint32_t image_seq, uint32_t vol_id,
                       struct leb *lebs)
{
    int count = 0;

    memset(lebs, 0, sizeof(struct leb) * MAX_LEBS);
    for (size_t off = 0; off + peb_size <= img_len; off += peb_size) {
        const uint8_t *ec = img + off;
        if (be32(ec) != UBI_EC_MAGIC || be32(ec + 24) != image_seq)
            continue;
        uint32_t vid_off = be32(ec + 16), data_off = be32(ec + 20);
        if (vid_off > peb_size - 64 || data_off >= peb_size)
            continue;
        const uint8_t *vid = ec + vid_off;
        if (be32(vid) != UBI_VID_MAGIC || be32(vid + 8) != vol_id)
            continue;
        uint32_t lnum = be32(vid + 12);
        uint64_t sqnum = be64(vid + 40);
        if (lnum >= MAX_LEBS)
            continue;
        if (!lebs[lnum].data || sqnum > lebs[lnum].sqnum) {
            lebs[lnum].data = ec + data_off;
            lebs[lnum].size = peb_size - data_off;
            lebs[lnum].sqnum = sqnum;
        }
        if ((int)lnum + 1 > count)
            count = lnum + 1;
    }
    return count;
}

/* The volume named `name`'s ID in image image_seq, from its volume table;
 * -1 if there is none */
static long find_volume(uint32_t image_seq, const char *name)
{
    static struct leb lebs[MAX_LEBS];

    if (!volume_lebs(image_seq, UBI_LAYOUT_VOL, lebs) || !lebs[0].data)
        return -1;
    for (long i = 0; (size_t)(i + 1) * 172 <= lebs[0].size && i < 128; i++) {
        const uint8_t *r = lebs[0].data + i * 172;
        uint16_t nlen = (uint16_t)(r[14] << 8 | r[15]);
        if (nlen == strlen(name) && !memcmp(r + 16, name, nlen))
            return i;
    }
    return -1;
}

/** UBIFS: the files' nodes **/

#define UBIFS_MAGIC 0x06101831
#define UBIFS_INO_NODE  0
#define UBIFS_DATA_NODE 1
#define UBIFS_DENT_NODE 2
#define UBIFS_BLOCK_SIZE 4096
#define MAX_BLOCKS 64           /* 256 KB: far more than either file */

struct found {
    const char *name;
    uint64_t dent_sqnum, inum;
    uint64_t ino_sqnum, size;
    const uint8_t *block[MAX_BLOCKS];
    uint64_t block_sqnum[MAX_BLOCKS];
};

/* Call fn on each node in the volume's logical blocks */
static void each_node(const struct leb *lebs, int count,
                      void (*fn)(const uint8_t *node, uint32_t len,
                                 void *ctx), void *ctx)
{
    for (int l = 0; l < count; l++) {
        const uint8_t *b = lebs[l].data;
        size_t leb_size = lebs[l].size;
        if (!b)
            continue;
        for (size_t off = 0; off + 24 <= leb_size; ) {
            const uint8_t *n = b + off;
            uint32_t len = le32(n + 16);
            if (le32(n) != UBIFS_MAGIC || len < 24 || off + len > leb_size) {
                off += 8;
                continue;
            }
            fn(n, len, ctx);
            off += (len + 7) & ~7u;
        }
    }
}

/* Pass 1: the directory entries naming the files */
static void find_dents(const uint8_t *n, uint32_t len, void *ctx)
{
    struct found *f = ctx;

    if (n[20] != UBIFS_DENT_NODE || len < 56)
        return;
    uint16_t nlen = le16(n + 50);
    if (56u + nlen > len)
        return;
    for (; f->name; f++) {
        uint64_t sqnum = le64(n + 8);
        if (nlen == strlen(f->name) && !memcmp(n + 56, f->name, nlen) &&
            sqnum > f->dent_sqnum) {
            f->dent_sqnum = sqnum;
            f->inum = le64(n + 40);     /* 0: deleted */
        }
    }
}

/* Pass 2: the files' inodes, for their sizes, and their data blocks */
static void find_data(const uint8_t *n, uint32_t len, void *ctx)
{
    struct found *f = ctx;
    uint32_t inum = le32(n + 24);
    uint32_t key = le32(n + 28);
    uint64_t sqnum = le64(n + 8);

    for (; f->name; f++) {
        if (!f->inum || inum != f->inum)
            continue;
        if (n[20] == UBIFS_INO_NODE && len >= 56 && sqnum > f->ino_sqnum) {
            f->ino_sqnum = sqnum;
            f->size = le64(n + 48);
        } else if (n[20] == UBIFS_DATA_NODE && len >= 48) {
            uint32_t blk = key & 0x1fffffff;
            if (blk < MAX_BLOCKS && sqnum > f->block_sqnum[blk]) {
                f->block_sqnum[blk] = sqnum;
                f->block[blk] = n;
            }
        }
    }
}

/* The file's bytes, its blocks decompressed; NULL on a damaged node */
static uint8_t *file_bytes(const struct found *f, size_t *size)
{
    uint8_t *buf;

    if (f->size > (uint64_t)MAX_BLOCKS * UBIFS_BLOCK_SIZE)
        return NULL;
    buf = calloc(1, MAX_BLOCKS * UBIFS_BLOCK_SIZE);
    if (!buf)
        return NULL;
    for (size_t b = 0; b * UBIFS_BLOCK_SIZE < f->size; b++) {
        const uint8_t *n = f->block[b];
        if (!n)
            continue;                   /* a hole reads as zeros */
        uint32_t len = le32(n + 16);
        uint32_t usize = le32(n + 40);
        uint16_t compr = le16(n + 44);
        const uint8_t *data = n + 48;
        size_t clen = len - 48, out = UBIFS_BLOCK_SIZE;
        uint8_t *dst = buf + b * UBIFS_BLOCK_SIZE;

        if (compr == 0 && clen <= UBIFS_BLOCK_SIZE)
            memcpy(dst, data, clen);
        else if (compr == 1 && lzo1x_decompress(data, clen, dst, &out) &&
                 out == usize)
            ;
        else {
            fprintf(stderr, "  block %u uses compression %u, which this "
                    "tool cannot read\n", (unsigned)b, compr);
            free(buf);
            return NULL;
        }
    }
    *size = (size_t)f->size;
    return buf;
}

/** writing the file **/

static void report(void (*say)(const char *, void *), void *ctx,
                   const char *fmt, ...)
{
    char line[2400];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    say(line, ctx);
}

int h2_btfile_extract(const char *flash, const char *outdir,
                      void (*say)(const char *line, void *ctx), void *ctx)
{
    static struct leb lebs[MAX_LEBS];
    struct found files[] = {
        { "BCM4343A1_001.002.009.0122.0538.hcd", 0, 0, 0, 0, {0}, {0} },
        { "csr8811.psr", 0, 0, 0, 0, {0}, {0} },
        { NULL, 0, 0, 0, 0, {0}, {0} },
    };
    int written = 0;

    FILE *fp = fopen(flash, "rb");
    if (!fp) {
        report(say, ctx, "Could not open %s", flash);
        return -1;
    }
    fseek(fp, 0, SEEK_END);
    img_len = (size_t)ftell(fp);
    fseek(fp, 0, SEEK_SET);
    img = malloc(img_len);
    if (!img || fread(img, 1, img_len, fp) != img_len) {
        fclose(fp);
        report(say, ctx, "Could not read %s", flash);
        written = -1;
        goto out;
    }
    fclose(fp);
    report(say, ctx, "Reading %s", flash);

    if (!find_peb_size()) {
        report(say, ctx,
               "This is not a dump of an H2's flash: no UBI image in it.");
        written = -1;
        goto out;
    }

    /* Each UBI image on the flash, by its sequence number; the stock
     * system is the one with a "rootfs" volume */
    uint32_t seen[16];
    int nseen = 0;
    for (size_t off = 0; off + peb_size <= img_len && !written;
         off += peb_size) {
        if (be32(img + off) != UBI_EC_MAGIC)
            continue;
        uint32_t seq = be32(img + off + 24);
        int dup = 0;
        for (int i = 0; i < nseen; i++)
            dup |= seen[i] == seq;
        if (dup || nseen == 16)
            continue;
        seen[nseen++] = seq;

        long vol = find_volume(seq, "rootfs");
        if (vol < 0)
            continue;
        int count = volume_lebs(seq, (uint32_t)vol, lebs);
        if (!count)
            continue;

        each_node(lebs, count, find_dents, files);
        each_node(lebs, count, find_data, files);

        mkdir_p(outdir);
        for (struct found *f = files; f->name; f++) {
            size_t size;
            if (!f->inum)
                continue;
            uint8_t *bytes = file_bytes(f, &size);
            if (!bytes) {
                report(say, ctx, "%s is in the flash but could not be read.",
                       f->name);
                continue;
            }
            char out[2200];
            snprintf(out, sizeof out, "%s%c%s", outdir, SEP, f->name);
            FILE *o = fopen(out, "wb");
            if (!o || fwrite(bytes, 1, size, o) != size) {
                report(say, ctx, "Could not write %s", out);
                if (o)
                    fclose(o);
                free(bytes);
                continue;
            }
            fclose(o);
            free(bytes);
            report(say, ctx, "Wrote %s (%u bytes)", out, (unsigned)size);
            written++;
        }
    }

    if (!written)
        report(say, ctx, "No Bluetooth file found in this flash.img.");
out:
    free(img);
    img = NULL;
    img_len = 0;
    return written;
}

#ifndef H2_BTFILE_LIB

/** finding the card **/

static int file_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

/* The folder holding the program, with a separator at the end */
static void exe_dir(const char *argv0, char *dir, size_t size)
{
    const char *s1 = strrchr(argv0, '/'), *s2 = strrchr(argv0, '\\');
    const char *s = s1 > s2 ? s1 : s2;
    size_t n = s ? (size_t)(s - argv0 + 1) : 0;

    if (n >= size)
        n = 0;
    memcpy(dir, argv0, n);
    dir[n] = '\0';
}

static int done(int status)
{
#ifdef _WIN32
    /* A double-click opens a window that would close at once */
    printf("\nPress Enter to close.\n");
    getchar();
#endif
    return status;
}

static void print_line(const char *line, void *ctx)
{
    (void)ctx;
    printf("%s\n", line);
}

int main(int argc, char **argv)
{
    char here[1024], flash[2048], outdir[2100];

    exe_dir(argv[0], here, sizeof here);
    if (argc > 1)
        snprintf(flash, sizeof flash, "%s", argv[1]);
    else {
        /* Beside the program, or at the root of the card it is on */
        snprintf(flash, sizeof flash, "%sflash.img", here);
        if (!file_exists(flash))
            snprintf(flash, sizeof flash, "%s..%c..%cflash.img",
                     here, SEP, SEP);
    }
    if (argc > 2)
        snprintf(outdir, sizeof outdir, "%s", argv[2]);
    else {
        /* .rockbox/bluetooth beside flash.img */
        char root[2048];
        snprintf(root, sizeof root, "%s", flash);
        char *s1 = strrchr(root, '/'), *s2 = strrchr(root, '\\');
        char *s = s1 > s2 ? s1 : s2;
        if (s)
            s[1] = '\0';
        else
            root[0] = '\0';
        snprintf(outdir, sizeof outdir, "%s.rockbox%cbluetooth", root, SEP);
    }

    if (!file_exists(flash)) {
        printf("No flash.img found. Make one with the bootloader's Dump "
               "entire flash, then run this from the card's .rockbox%ctools "
               "folder, or give its path:\n  h2_btfile flash.img\n", SEP);
        return done(1);
    }
    if (h2_btfile_extract(flash, outdir, print_line, NULL) <= 0)
        return done(1);
    printf("Done: Bluetooth can be turned on under System > Bluetooth.\n");
    return done(0);
}

#endif

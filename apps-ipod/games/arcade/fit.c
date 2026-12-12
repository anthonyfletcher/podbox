/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The stretch of fit.h, after Martin Curkovic's for his iPod photo port.
 * Each panel pixel covers a little less than a game pixel: inside one it
 * takes its colour, across two it mixes them by how much of each it covers.
 * Every game pixel so carries the same weight wherever it lands, and a
 * sprite keeps its shape as it moves. Trap: a mix pushed toward the larger
 * part looks sharper, but makes a stroke one or two pixels wide by where
 * it falls.
 * Rows and columns stretch alike, so one table serves both. At 220 wide
 * the mixes are in eighths, and fit_arm.S does both passes on the player.
 *
 * Parts, in order:
 *   - the stretch
 *   - a page
 ****************************************************************************/
#include <string.h>
#include "config.h"
#include "system.h"
#include "lcd.h"
#include "games/arcade/fit.h"

#if ARCADE_FIT
bool fit_on = true;

/* ---- the stretch --------------------------------------------------------- */

/* A pixel with its channels apart, room above each to be summed in */
#define MASK 0x07e0f81fu

static inline uint32_t spread(unsigned pixel)
{
    uint32_t v = (uint16_t)_LCD_UNSWAP_COLOR((uint16_t)pixel);
    return (v | v << 16) & MASK;
}

static inline fb_data collapse(uint32_t s)
{
    return _LCD_UNSWAP_COLOR((uint16_t)(s | s >> 16));
}

/* w thirty-seconds of b, the rest a */
static inline uint32_t blend(uint32_t a, uint32_t b, unsigned w)
{
    return ((a * (32 - w) + b * w) >> 5) & MASK;
}

/* The first game pixel panel pixel i covers, and the next one's share of
 * it, set once */
static uint8_t from[LCD_WIDTH], share[LCD_WIDTH];
static bool tables;

#if defined(CPU_ARM) && LCD_WIDTH == 220 && LCD_PIXELFORMAT == RGB565
#define FIT_ARM
/* row()'s and draw_row()'s loops in fit_arm.S: game pixels to a stretched
 * row, and two stretched rows mixed k eighths of b into the panel */
void fit_row_arm(const uint8_t *src, uint32_t *out,
                 const uint32_t palette[256]);
void fit_mix_arm(const uint32_t *a, const uint32_t *b, fb_data *d, int k);
#endif

static uint32_t palette[256];
/* Two game rows already stretched sideways, an even one and an odd one */
static uint32_t wide[2][LCD_WIDTH];
static int held[2];

static void make_tables(void)
{
    for (int i = 0; i < LCD_WIDTH; i++) {
        int s = i * 160 / LCD_WIDTH;
        int over = (i + 1) * 160 - (s + 1) * LCD_WIDTH;

        from[i] = s;
        share[i] = over > 0 ? over * 32 / 160 : 0;
    }
    tables = true;
}

void fit_palette(const uint32_t lut2[256])
{
    for (int i = 0; i < 256; i++)
        palette[i] = spread(lut2[i]);
}

void fit_begin(void)
{
    if (!tables)
        make_tables();
    held[0] = held[1] = -1;
}

/* Game row y stretched sideways: from the game's pixels px, or where that
 * is NULL from the framebuffer's top left */
static const uint32_t *row(int y, const uint8_t *px, int width,
                           const fb_data *fb, int stride)
{
    static uint32_t in[160];
    uint32_t *out = wide[y & 1];

    if (held[y & 1] == y)
        return out;
    held[y & 1] = y;
#ifdef FIT_ARM
    if (px && !((uintptr_t)(px + y * width) & 3)) {
        fit_row_arm(px + y * width, out, palette);
        return out;
    }
#endif
    for (int x = 0; x < 160; x++)
        in[x] = px ? palette[px[y * width + x]] : spread(fb[y * stride + x]);
    for (int x = 0; x < LCD_WIDTH; x++) {
        unsigned s = from[x], w = share[x];

        out[x] = w ? blend(in[s], in[s + 1], w) : in[s];
    }
    return out;
}

/* Panel row FIT_TOP + dy of the picture */
static void draw_row(int dy, const uint8_t *px, int width, fb_data *fb,
                     int stride)
{
    int y = from[dy];
    unsigned w = share[dy];
    const uint32_t *a = row(y, px, width, fb, stride);
    const uint32_t *b = w ? row(y + 1, px, width, fb, stride) : a;
    fb_data *d = fb + (FIT_TOP + dy) * stride;

#ifdef FIT_ARM
    fit_mix_arm(a, b, d, w / 4);
#else
    for (int x = 0; x < LCD_WIDTH; x++)
        d[x] = collapse(w ? blend(a[x], b[x], w) : a[x]);
#endif
}

void fit_rows(const uint8_t *px, int width, fb_data *fb, int stride,
              int first, int last)
{
    for (int dy = fit_top(first) - FIT_TOP; dy < fit_end(last) - FIT_TOP;
         dy++)
        draw_row(dy, px, width, fb, stride);
}

/* ---- a page -------------------------------------------------------------- */

#define PAGE_X0 ((LCD_WIDTH - 160) / 2)
#define PAGE_Y0 ((LCD_HEIGHT - 120) / 2)

void fit_page(unsigned bg)
{
    fb_data *fb = FBADDR(0, 0);
    int stride = (int)(FBADDR(0, 1) - FBADDR(0, 0));

    lcd_set_foreground(bg);
    if (fit_on) {
        fit_begin();
        /* From the bottom up: no row is written before it has been read */
        for (int dy = FIT_H - 1; dy >= 0; dy--)
            draw_row(dy, NULL, 0, fb, stride);
        lcd_fillrect(0, 0, LCD_WIDTH, FIT_TOP);
        lcd_fillrect(0, FIT_TOP + FIT_H, LCD_WIDTH,
                     LCD_HEIGHT - FIT_TOP - FIT_H);
    } else {
        for (int y = 119; y >= 0; y--)
            memmove(fb + (PAGE_Y0 + y) * stride + PAGE_X0, fb + y * stride,
                    160 * sizeof(*fb));
        lcd_fillrect(0, 0, LCD_WIDTH, PAGE_Y0);
        lcd_fillrect(0, PAGE_Y0 + 120, LCD_WIDTH, LCD_HEIGHT - PAGE_Y0 - 120);
        lcd_fillrect(0, PAGE_Y0, PAGE_X0, 120);
        lcd_fillrect(PAGE_X0 + 160, PAGE_Y0, LCD_WIDTH - PAGE_X0 - 160, 120);
    }
}
#endif /* ARCADE_FIT */

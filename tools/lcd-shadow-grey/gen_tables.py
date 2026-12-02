#!/usr/bin/env python3
"""Writes firmware/drivers/lcd-shadow-grey-tables.c: the tables the 4G's
RGB565-to-four-greys conversion reads.

    python3 tools/lcd-shadow-grey/gen_tables.py > firmware/drivers/lcd-shadow-grey-tables.c

- lcd_shadow_luma_hi/lo: three times Rec. 709 luma in Q8, split by the
  pixel's high and low byte, so the sum of one entry from each, shifted down
  by 8, is the pixel's luma on a 0..765 scale.
- lcd_shadow_threshold: the 8x8 Bayer matrix as thresholds of 8..248. They
  stay 8 clear of each end so the four exact greys, as RGB565 rounds them,
  come out as themselves.
- lcd_shadow_level: luma plus threshold, 0..1013, to the panel's value, 0
  white to 3 black.
- lcd_shadow_linear: luma, 0..765, to linear light, 0..4095, at gamma 2.2,
  for the art diffusion. The panel's four levels are taken to sit where
  luma 0, 255, 510 and 765 do until the screen is calibrated.
- lcd_shadow_noise: 32x32 blue noise, 0..255, by void and cluster, which the
  small art's diffusion nudges its thresholds with.

Bayer rather than blue noise for the conversion: on this panel a flat grey
between two levels is an even texture under Bayer and a maze under blue
noise, and photographs are diffused separately.
"""
import math


def bayer(n):
    m = [[0]]
    while len(m) < n:
        k = len(m)
        m = [[4 * m[y % k][x % k] + [[0, 2], [3, 1]][y // k][x // k]
              for x in range(2 * k)] for y in range(2 * k)]
    return m


def blue_noise(n, sigma):
    """Void and cluster on an n x n torus: each pixel's rank, as 0..255."""
    size = n * n
    g = [math.exp(-(min(x, n - x) ** 2 + min(y, n - y) ** 2) / (2 * sigma * sigma))
         for y in range(n) for x in range(n)]

    def toggle(e, p, s):
        px, py = p % n, p // n
        for y in range(n):
            gy = ((y - py) % n) * n
            for x in range(n):
                e[y * n + x] += s * g[gy + (x - px) % n]

    def tightest(e, b):
        return max((i for i in range(size) if b[i]), key=lambda i: e[i])

    def roomiest(e, b):
        return min((i for i in range(size) if not b[i]), key=lambda i: e[i])

    seed = 12345

    def rnd():
        nonlocal seed
        seed = (seed * 1103515245 + 12345) & 0x7fffffff
        return seed / 0x7fffffff

    b, e, ones = [0] * size, [0.0] * size, 0
    while ones < size // 10:
        p = int(rnd() * size)
        if not b[p]:
            b[p] = 1
            toggle(e, p, 1)
            ones += 1
    while True:
        c = tightest(e, b)
        b[c] = 0
        toggle(e, c, -1)
        v = roomiest(e, b)
        if v == c:
            b[c] = 1
            toggle(e, c, 1)
            break
        b[v] = 1
        toggle(e, v, 1)

    rank = [0] * size
    b1, e1 = b[:], e[:]
    for r in range(ones - 1, -1, -1):
        c = tightest(e1, b1)
        rank[c] = r
        b1[c] = 0
        toggle(e1, c, -1)
    for r in range(ones, size):
        v = roomiest(e, b)
        rank[v] = r
        b[v] = 1
        toggle(e, v, 1)
    return [rank[i] * 256 // size for i in range(size)]


def table(name, ctype, values, per_line):
    out = ["const %s %s[%d] =\n{" % (ctype, name, len(values))]
    for i in range(0, len(values), per_line):
        out.append("    " + ", ".join(str(v) for v in values[i:i + per_line]) + ",")
    out.append("};\n")
    return "\n".join(out)


def main():
    hi = [3 * ((h >> 3) * 444 + ((h & 7) << 3) * 741) for h in range(256)]
    lo = [3 * ((l >> 5) * 741 + (l & 31) * 156) for l in range(256)]
    threshold = [8 + b * 240 // 63 for row in bayer(8) for b in row]
    level = [3 - (v >= 255) - (v >= 510) - (v >= 765) for v in range(1024)]
    linear = [round(4095 * (v / 765) ** 2.2) for v in range(766)]

    print("/* Written by tools/lcd-shadow-grey/gen_tables.py; edit that, not this. */")
    print('#include <stdint.h>\n#include "lcd-shadow-grey.h"\n')
    print(table("lcd_shadow_luma_hi", "uint32_t", hi, 8))
    print(table("lcd_shadow_luma_lo", "uint32_t", lo, 8))
    print(table("lcd_shadow_threshold", "uint8_t", threshold, 8))
    print(table("lcd_shadow_level", "uint8_t", level, 32))
    print(table("lcd_shadow_linear", "uint16_t", linear, 16))
    print(table("lcd_shadow_noise", "uint8_t", blue_noise(32, 1.5), 32))


main()

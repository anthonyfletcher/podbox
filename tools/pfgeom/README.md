# pfgeom — checking what the carousel does and does not draw

The album-covers carousel makes two claims about its own geometry, and both are
the sort whose failure shows up as a stripe of stale framebuffer that nothing
later repaints — on one album shape, at one point in one scroll, on hardware.
`pfgeom` decides them on the host instead. It mirrors the carousel's projection,
cull and draw order and renders frames across the whole settings space.

**The cull.** The carousel does not draw the parts of a cover that a nearer one
already hides (`cull_side()` and `slide_covers()` in
`apps-ipod/screens/covers/carousel.c`), which is worth about a quarter of the
pixels in a scrolling frame. `pfgeom` renders each frame twice — once with the
cull and once without — and compares **which slide finished on top of every
pixel**. That is the exact test: the topmost writer is what picks the colour, so
if the two renders agree everywhere then the cull removed only pixels that were
going to be painted over anyway.

**The clear and the flush.** Both are sized to the rows the covers can reach,
worked out up front by `slide_rows()`, rather than to the whole viewport.
`pfgeom` checks that band against the rows a render really wrote. The bound
carries `PF_ROW_MARGIN` because `dy` dips just under `PFREAL_ONE` at the outer
edge of a cover as wide as `DISPLAY_WIDTH`, and the lower loop's ceiling turns
any shortfall into a whole extra row.

**The divisions.** The render's column walk divides by multiplying, and a
quotient one out moves a row or a column. Before the sweep, `pfgeom` checks both
helpers against plain division over every value the render can reach and well
beyond it.

It sweeps the settings that move the geometry (centre margin, slide tuck,
parallel slides), the two things that resize the viewport (status bar height and
caption band), the scroll in both directions, and — the case that catches real
bugs — covers of different shapes, since art keeps its aspect ratio and a tall
or wide cover does not decode to the same size as a square one.

Nothing here is built or shipped. It has no Rockbox headers and no dependencies.

```sh
gcc -O2 -W -Wall -Wextra -std=gnu11 -o pfgeom tools/pfgeom/pfgeom.c
./pfgeom          # the sweep; exit status is 0 only if nothing went stale
./pfgeom -x       # compare dy at every column instead of sampling three
./pfgeom -v       # print every frame, not just the failures
./pfgeom -r 12    # reflection rows to check (24 by default, 0 for none)
./pfgeom -z -m    # today's motion against the stock iPod's, per wheel script
./pfgeom -z -mm   # the same, then the cull swept under the stock motion
./pfgeom -z -m0   # the comparison with Spacing off
```

`-m` drives both motions through the same wheel scripts at frame periods of
50 and 70 ms, the 5G's paused and playing rates, and prints for each the
covers travelled, frames drawn, how long it kept drawing, culled pixels a
frame (mean and worst), pixels in all, edge pixels for anti-aliasing, and
`order`: pixels where a farther cover was drawn over a nearer one. `-z`
draws the stock covers by how far they are turned rather than by distance
from the middle; without it `order` shows why.

`-x` is the one worth knowing about. `slide_covers()` decides whether one slide
hides another by comparing how compressed each is at three columns — the two
ends of the overlap and the middle — rather than at all of them, because it runs
per frame on the device. `-x` compares every column, so running both says
whether the sampling ever gets a different answer from the exhaustive check. It
does not, across the whole sweep.

**Update this file's mirror when `carousel.c`'s geometry changes.** The banner
in `pfgeom.c` marks the copied region: the fixed-point helpers, `fsin`,
`recalc_offsets`, `coverflow_idle`, `coverflow_animate`, `slide_x_range`,
`slide_dy_at`, `slide_covers`, `cull_side`, and the column walk and draw order
out of `render_slide_clipped`/`coverflow_render`. A mirror that has drifted
still passes — it is checking itself — so the answer it gives is only worth what
the copy is.

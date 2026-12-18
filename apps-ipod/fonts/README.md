# Fonts the application ships

Faces the firmware itself needs, as opposed to the ones a theme brings.
`bundle-theme.sh` copies them into `/.rockbox/fonts/`.

**They live here because a theme is not a dependency.** Every other face on
the player arrives inside `themes/scrim/`, which `bundle-theme.sh` copies
wholesale -- so a theme that stops using a face takes it off the device, and
anything in the core that named it falls back to the system font without
saying so. A face the core cannot do without belongs to the core.

## `NN-noto-serif-figures.fnt`

Spun's card numbers: Noto Serif Bold, subset to the seventeen glyphs a figure
needs (space, `%,-./`, `0`-`9`, `:`). The full face carries the whole BMP and
is 6 MB; these are three kilobytes and one and a half.

Regenerate with `.build/fonts/mkfigures.py <size>`. Neither that script nor
the full faces it reads are in this tree -- `.build/` is a scratch directory
-- which is why the built files are committed: a fresh clone has no way to
make them.

## `18-`, `20-`, `24-` and `28-noto-serif.fnt`

The reader's other sizes, beside the 22 point that Scrim brings as its
default, so Larger Text and Smaller Text have somewhere to go: those two step
through whatever sizes of the reading font are installed. Full Noto Serif,
as the 22 is -- every glyph the sans set has, so a book in any script the
interface reads stays readable at every size -- which is why each is 2.5 to
5 MB.

Built by `.build/fonts/mkserif.py`, which, like the masters it reads, is not
in this tree; hence the built files are committed.

## `24-spun-badges.fnt`

The plate icons on Spun's badge cards: thirteen Material Symbols at 24x24,
4bpp, from `0x21` with no gaps. `.build/fonts/mkbadges.py <png-folder>` builds
it and prints the mapping; the same order is in that script and in the
`ICON_*` block of `pv_tiles.c`.

Ours rather than more glyphs in the theme's `24x24-icons.fnt` for the reason
above, and for one more: that face's codepoint table is generated from a
folder that is not in this tree either, so an entry in it can only ever be
checked against the screen -- which is exactly where a wrong icon looks
plausible.

`12-spun-badges.fnt` is the same thirteen at half size, for the iPod 4G's
screen: each 2x2 block is ink where at least half covered.

## `33-` and `20-signal-path.fnt`

The node icons on the Signal Path screen: Material Symbols, square, 4bpp,
from `0x21` with no gaps, in the order of `enum icon` in
`screens/system/signal_path.c`. `.build/fonts/mksigpath.py <png-folder>`
builds both from Google's PNG downloads (Fill 1, weight 400, grade 0).
The screen reads at most 13 KB of a file: a new icon may need more.

The 33 is the 48 dp downloads scaled down, odd so that it centres in a
circle centred on a pixel; an even size sits half a pixel off. The 20 is the
iPod 4G's, from the 20 dp downloads at optical size 20, pixel for pixel, each
pixel full ink or none: any blend would be a grey between two of the panel's
four, which it dithers. A 4G set scaled down from the larger icons is mush.
Being even, the 4G's icons sit in circles centred between pixels.

The screen reads the file itself rather than through `font_load()`, which
allocates and so rebuffers a playing track; that is why the glyphs must stay
square and contiguous.

## `33-` and `20-system-info.fnt`

The card icons on the System Info screen, made the same way as Signal
Path's: `.build/fonts/mksysinfo.py <png-folder>`, in the order of `enum icon`
in `screens/system/system_info.c`. The battery's two downloads are told
apart by a suffix after the size: `_in` is the charging one.

## `33-` and `20-bg-tasks.fnt`

The card icons on the Background Tasks screen, made the same way:
`.build/fonts/mkbgtasks.py <png-folder>`, in the order of `enum icon` in
`screens/system/bg_task_info.c`.

## Licences

Both faces are drawn from someone else's work, so the full licence text of
each sits beside them here and `bundle-theme.sh` puts it on the player with
the fonts. Scrim carries the same two texts, but a theme is not a dependency:
these have to stand on their own.

- Material Design Icons (`NN-spun-badges`, `NN-signal-path`, `NN-system-info`,
  `NN-bg-tasks`)
  - Created by Google (https://fonts.google.com/icons)
  - Apache License Version 2.0 — `LICENSE-Material-Design-Icons.txt`
- Noto Serif (`NN-noto-serif-figures`, `NN-noto-serif`)
  - Copyright 2022 The Noto Project Authors (https://github.com/notofonts/latin-greek-cyrillic)
  - SIL Open Font License, Version 1.1 — `LICENSE-Noto.txt`

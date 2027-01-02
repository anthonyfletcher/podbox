# Custom skin tags

Extra skin tags added by this build on top of the standard
Rockbox skin language. They work in `.wps`, `.sbs` and `.fms` files exactly
like built-in tags.

The `.fms` is the radio's tuner, **Playlists > Radio**, named by `fms:` in
the theme's `.cfg`. Its radio tags read the tuner's stations; see [the radio
tags](#changed-behaviour-the-radio-tags-read-the-stations).

**These tags are specific to this firmware.** A theme that uses them will not
render correctly on stock Rockbox or on themes.rockbox.org — the tags simply
won't be recognised there. Keep that in mind if you plan to share a theme.

## Before you start

This is an *extension* reference, not an introduction: it assumes you already
write Rockbox skins. If you do not, start with the skin section of the
[Rockbox manual](https://www.rockbox.org/manual.shtml), which covers the file
types and the syntax everything below builds on.

Two things from the base language come up constantly here:

- **`%Fl(id, file, size)` and `%Vl(...)`** load fonts and declare viewports, and
  both take a *font id* — the number several tags below want when you ask them
  to measure text in a font other than the current one.
- **Measuring text outside the viewport that will draw it.** Anywhere you decide
  layout before a viewport's font is in effect, a measurement taken without an
  explicit font id is made in the wrong font. Pass the id. `%tw` below says so
  again, because it is the usual way to get bitten.

Notation used below: `i` = integer, `s` = string, `t` = a single tag (e.g.
`%it`), `[...]` = any one of, `|` = following arguments optional, `*` = the
preceding group repeats.

## Quick index

| Tag | |
|---|---|
| [`%tw(text[, fontid])`](#twtext-fontid--text-width-in-pixels) | text width in pixels |
| [`%Vw`, `%Vh`](#vw--vh--current-viewport-width--height) | current viewport width, height |
| [`%Vy([height])`](#vyheight--the-height-of-the-line-text-sits-in) | height of the line box |
| [`%Vt(colour[, x, y, blur, opacity])`](#vtcolour-x-y-blur-opacity--drop-shadow-behind-the-text) | text shadow |
| [`%Vk(top, height[, align])`](#vktop-height-align--stack-viewports-and-centre-them) | stack viewports and centre them |
| [`%wr(n, text)`](#wrn-text--nth-word-wrapped-line) | nth word-wrapped line |
| [`%wt(text[, align[, fallback]])`](#wttext-align-fallback--wrapped-aligned-text-box) | wrapped, aligned text box |
| [`%sel(subject, key, value, ...[, default])`](#selsubject-key1-value1-key2-value2--default--pick-by-match) | pick by match |
| [`%sl(text)`](#sltext--string-length) | string length |
| [`%sf(haystack, needle)`](#sfhaystack-needle--find-substring) | find substring |
| [`%pd(n, text)`](#pdn-text--pad-or-truncate-to-n-columns) | pad or truncate |
| [`%trm(text, chars)`](#trmtext-chars--strip-characters-from-both-ends) | strip characters from both ends |
| [`%ma(a, op, b)`](#maa-op-b--integer-arithmetic) | integer arithmetic |
| [`%Sb(bars[, align, radius, gap, peak, peakcolour, segment, segmentgap])`](#sbbars-align-radius-gap-peak-peakcolour-segment-segmentgap--spectrum-analyser) | spectrum analyser |
| [`%bsp`](#bsp--sleep-timer-remaining-as-a-percentage) | sleep timer remaining, as a percentage |
| [`%prb`, `%pbp`](#prb--pbp--the-audiobooks-time-left-and-how-much-is-heard) | the audiobook's time left, and how much is heard |
| [`%ms`](#ms--scrubbing) | the wheel is moving the play position |
| [`%Bt`](#bt--bluetooth) | Bluetooth off, on, connected, streaming or searching |
| [`%Qkt`, `%Qkl`, `%Qkr`, `%Qkb`](#qkt--qkl--qkr--qkb--the-button-for-each-quickscreen-side) | the button for each quickscreen side |
| [`%tP(x, y, width, height[, image][, vertical][, ruler, N][, scale, image])`](#tpx-y-width-height-image-vertical-ruler-n-scale-image--the-radios-station-marks) | a mark at each radio station |
| [`%lb`](#lb--background-index-building) | background work running |
| [`%lw`](#lw--foreground-work-in-progress) | foreground work running |
| [`%la`](#la--animated-spinner-frame) | spinner frame |
| [`%La(offset[, nowrap, radius, filters])`](#laoffset-nowrap-radius-filters--list-item-album-art) | a list row's cover |
| [`%Ld`](#ld--does-the-list-on-screen-draw-art-rows) | does this list draw art rows |
| [`%Lb(label, width, height[, tile, art height])`](#lblabel-width-height-tile-art-height--art-row-height) | changed: art row height |
| [`%Lk`](#lk--what-kind-of-row-this-is) | kind of row |
| [`%Lp`](#lp--the-rows-number-among-the-tracks) | row's number among the tracks |
| [`%Ls`](#ls--the-rows-disc) | row's disc, on an album of several |
| [`%Lz`](#lz--a-track-rows-length) | a track row's length |
| [`%Lv`](#lv--a-setting-rows-value) | a setting row's value |
| [`%Lr`](#lr--how-far-along-a-row-is) | how far along a number setting, book or episode is |
| [`%LP`](#lp--is-this-row-playing) | is this row playing |
| [`%Lm`](#lm--is-this-row-ticked) | is this row ticked |
| [`%LH([field])`](#lhfield--the-lists-header) | the album, book or show over its tracks |
| [`%LB(x, y, width, height, thumb)`](#lbx-y-width-height-thumb--a-scroll-bars-thumb) | changed: a scroll bar's thumb, sized to the page |
| [`%Cl(...[, filters, radius, label])`](#changed-behaviour-cl-album-art-filters-rounded-corners-and-names) | changed: art filters, a reflection, a turn, corners, names |
| [`%Cd([name][, x, y, width, height])`](#showing-part-of-an-artwork) | changed: named art, a window of it |
| [`%dr(...[, opacity, radius])`](#changed-behaviour-dr-opacity-and-rounded-corners) | changed: tint, rounded corners |
| [`!rrggbb`](#changed-behaviour-fixed-colours-rrggbb) | a colour dynamic colours leave alone |
| [`accent`, `dominant`, `vivid`](#palette-colours-accent-dominant-and-vivid) | the album's colours |
| [`%cs`](#changed-behaviour-cs-screen-numbers) | changed: screen numbers |
| [`%QT` … `%Ql`](#changed-behaviour-the-q-tags-take-over-the-quickscreen) | changed: skin the quickscreen |
| [`%Tl([seconds])`](#changed-behaviour-tl-means-any-recent-input) | changed: any recent input |
| [`%St(name)`](#changed-behaviour-st-with-a-setting-this-build-lacks) | changed: a missing setting reads as off |
| [`%ft(file, key)`](#changed-behaviour-ft-key-matching) | changed: key matching |
| [`%pL(vu)`, `%pR(vu)`](#changed-behaviour-pl-and-pr-a-vu-reading) | changed: the peak level, moving like a VU needle |

---

## Text measurement

### `%tw(text[, fontid])` — text width in pixels

Returns the pixel width of `text` when drawn. With one argument it measures in
the **current viewport's font**; with a second argument it measures in an
explicit loaded font id (the number you pass to `%Fl` / the last field of `%Vl`).

`text` has to be a **tag** — `%tw(%it)`, not `%tw(Hello)`. A literal there fails
the skin at load. The same holds for `%wt`'s first argument and `%sel`'s subject.

The explicit-font form matters on a viewport-selection line (`%Vd`/`%VI`),
which does *not* run in your title's font — pass the font id so the
measurement is correct.

```
# Does the title fit on one 132px line of font 2? Pick single vs wrapped layout.
%?if(%tw(%it,2), >, 132)<%Vd(Title_Wrapped)|%Vd(Title_One_Line)>
```

Returns an integer, so use it inside `%if(...)` with `<`, `>`, `<=`, `>=`, `=`,
`!=`.

### `%Vw` / `%Vh` — current viewport width / height

The current viewport's width / height in pixels, as integers. Handy for writing
one layout that adapts instead of hard-coding pixel numbers.

```
%?if(%tw(%it), >, %Vw)<...too wide...|...fits...>
```

---

## Line boxes

### `%Vy([height])` — the height of the line text sits in

Sets the box a line of text is drawn in, in pixels. The text is centred
vertically in that box and `%Vs(invert)` fills it, so one number squares both
the text and the selection bar with a row that is taller than its font.

Bare, or with `-`, means the **current viewport's height** — what a skinned
list row wants. A number sets the box to exactly that many pixels.

Left out, the box is the font's height: a viewport taller than its font draws
the text against the top edge and inverts only a font-high stripe of the row.

```
# A 30px list row in a 22px font: text centred, selection covering the row.
%Vl(Rows,0,0,240,30,3)%Vy
%?Lc<%Vs(invert)>%s %LT
```

Like `%Vf` and `%Vb`, `%Vy` suppresses the line break, so declare it on the
viewport's own line and put the content on the line after — anything sharing a
line with it is carried into the next one.

---

## Stacks

### `%Vk(top, height[, align])` — stack viewports and centre them

Puts the viewport in a stack: every viewport naming the same `top` and
`height` is one stack, laid out in the band of the screen from `top` down
`height` pixels. The stack packs its members one under another and aligns the
block in the band — `t` top, `c` centred (the default) or `b` bottom.

What decides the layout is which members are **on show**. Each pass:

- the members go in the order of the `y` you declared them at, and members
  declared at the same `y` share a row;
- a row is as tall as its tallest member on show, and a row with none on show
  takes no room;
- the rows are packed and the block aligned in the band.

So a theme closes up a row by hiding it with `%Vd`, and swaps a one-line
title for a two-line one by showing the taller viewport instead; either way
the block re-centres. What a member holds is never weighed: a row showing an
empty tag still takes its room, so hide it if it should close up.

```
# A title of one line or two, then two rows, centred together beside a
# 120px cover at y=50.
%?if(%tw(%it,3),>,176)<%Vd(Title2)|%Vd(Title1)>%Vd(Artist)%?id<%Vd(Album)>
...
%Vl(Title1,136,0,176,22,3)%Vk(50,120)
%s%it
%Vl(Title2,136,0,176,44,3)%Vk(50,120)
%wt(%it,tl)
%Vl(Artist,136,44,176,20,5)%Vk(50,120)
%s%ia
%Vl(Album,136,64,176,20,5)%Vk(50,120)
%s%id
```

`Title1` and `Title2` both sit at `y` 0, so they share the first row, and
whichever is on show sets its height.

- Write `%Vk` on the viewport's own line, as `%Vf` is.
- The stack is laid out when the skin reaches its first member, so the `%Vd`
  that show or hide its members must come before it in the file.
- When the layout changes, every member is cleared where it stood and drawn
  again. Keep other viewports out of the band, or they may lose what they drew.
- A `%VB` viewport cannot be a member.
- A stack takes 32 members; a later one stays where its own line puts it.
- Rows that add up to more than the band start at its top and run past its
  bottom.

---

## Text shadow

### `%Vt(colour[, x, y, blur, opacity])` — drop shadow behind the text

Draws the viewport's text a second time underneath itself: offset, blurred and
in a colour of its own. It applies from the tag onwards to every line the
viewport draws, and survives a later `%Vs`, so the two can be written in either
order.

| | |
|---|---|
| `colour` | `rrggbb`, or `-` to switch the shadow off from here down |
| `x`, `y` | offset in pixels, -8 to 8. Default `1`, `1` — down and to the right |
| `blur` | softness radius in pixels, 0 to 3. Default `2`; `0` gives a hard edge |
| `opacity` | `0` invisible to `15` solid. Default `15` |

```
# White title over artwork, lifted off it by a soft dark shadow.
%Vl(Title,0,0,320,26,2)%Vy(26)
%Vf(FFFFFF)%Vt(000000,1,1,2,12)
%s%?it<%it|%fn>
```

Arguments are positional, so reaching a later one means writing `-` for the
ones before it — `%Vt(000000,-,-,3)` keeps the default offset and softens it.
Like `%Vf` and `%Vb`, `%Vt` suppresses the line break, so declare it on the
viewport's own line.

**Give the line room.** The shadow is clipped to the viewport but not to the
line, so one that reaches past the line box spills into the row below, where
that row's own drawing cuts it off. Make the box taller than the font by at
least the offset plus the blur — `%Vy` is the lever — or keep the shadow small.

**What it reaches.** Every line of skin-drawn text in the viewport, including
the rows of a skinned list (`%Lb`), and it follows scrolling text. `%wt` draws
its own way and takes no shadow, and neither do the rows of a list the theme
has not skinned. Text on a line taller than 48 pixels gets a hard-edged shadow
whatever the blur says.

**A blurred shadow is worked out on a half-resolution grid**, which is invisible
in a blur and keeps the cost down. `blur` 0 is drawn from the glyphs themselves
instead, so a hard shadow stays exactly as sharp as the text.

**What it costs.** One pass over the text's own box — its glyphs, a blur and
a composite — every time the line is drawn, and a scrolling line is drawn
again at every scroll step. One or two shadowed lines are comfortable; a
screenful of scrolling ones is not.

---

## Word wrap

### `%wr(n, text)` — nth word-wrapped line

`n` is a 0-based line index. `%wr` wraps `text` to the **current viewport's
width** (in its font), breaking on spaces and at line breaks in the text, and
returns the `n`th resulting line.
A `text` that already fits lands wholly on line 0, so lines 1+ come back empty.

Put each line on its own physical line inside a tall enough viewport:

```
%Vl(Song_Title,180,62,132,60,2)
%wr(0,%it)
%wr(1,%it)
%wr(2,%it)
```

`%wr` measures real glyph widths, so the break lands correctly whatever the
font or the letters in the title.

> **Layout note.** If your viewport-declaration line ends in a tag that carries
> "no line break" (most commonly `%Vf`), keep the `%wr` lines *below* it on their
> own lines — don't put `%wr(0,...)` on the same physical line as `%Vf`, or the
> no-break will merge the first two output lines together.

### `%wt(text[, align[, fallback]])` — wrapped, aligned text box

Draws `text` to **fill the current viewport**: word-wrapped to the viewport
width, the whole block aligned within the viewport, and ellipsised (`...`) if it
is taller than fits. Unlike `%wr` (which returns one line at a time for you to
place), `%wt` draws the entire block itself, which is what makes vertical
alignment possible.

- `align` — two characters: **vertical** `t`/`c`/`b` (top/centre/bottom) then
  **horizontal** `l`/`c`/`r` (left/centre/right). Default `tl`. E.g. `bl` =
  bottom-left, `cc` = centred, `tr` = top-right.
- `fallback` — an optional tag drawn when `text` is empty (e.g. the filename
  when a track has no title tag). The alignment does not accept `-`, so write
  it out to reach the fallback: `%wt(%it, tl, %fn)`.

**Eight lines at most.** A block that wraps past eight is cut there whatever the
viewport has room for, so a tall box wanting more lines than that needs `%wr`.

**Line breaks in the text are kept**, so a multi-paragraph comment shows as
paragraphs, and a blank line between them shows as a blank line. Each one counts
towards the eight. When the text overflows, the last line runs right up to the
`...`, so a word may be cut partway.

Because it fills the viewport, `%wt` goes *on* the viewport, not on its own
content line:

```
%Vl(Song_Title,180,54,132,40,2)%wt(%it, bl, %fn)
```

**Scrolling, on the play screen.** Put `%s` on the same line and text taller
than the box scrolls up through it instead of ending in `...`. It waits at the
top for the **Scroll Delay**, crawls up a pixel at a time at the **Scroll
Speed** until its last line reaches the bottom, waits again, and starts over
from the top. **Scroll Step** does not apply to it. Text that fits stays still
and is aligned as usual. The eight-line limit does not apply while it scrolls.

```
%Vl(Song_Title,5,85,230,28,2)%s%wt(%it,tl)
```

Only a `.wps` scrolls a `%wt`; in a `.sbs` the `%s` is ignored and the text is
ellipsised. With **Scrolling** switched off it is ellipsised as well.

**Why `bl` is useful for a title.** Size the box to two lines and bottom-align
it: a one-line title sits at the box bottom, a two-line title grows upward, and
the box *bottom* never moves. Put the artist at a fixed spot just below the box
and it stays snug to the title whether the title is one line or two — no
per-length layout switching, so nothing can get out of sync as the title loads.

It measures/wraps in the viewport's own font and colour (`%Vf` etc. apply), and
redraws as the text changes.

---

## Select / case

### `%sel(subject, key1, value1, key2, value2, ..., [default])` — pick by match

Evaluates `subject`, then returns the `value` paired with the first `key` equal
to it. A lone trailing argument (odd one out) is the default when nothing
matches; with no default and no match, `%sel` produces nothing.

Keys and values may each be a literal, a number, or a tag. `%sel` can be nested
(a value may itself be a `%sel`). Nesting `%sel` and the other tags here that
take a tag as an argument (such as `%sf`, `%pd`, `%trm`, `%ma`, `%wr`) stops at five
levels deep: a tag below that produces nothing.

```
# Map a list title to an icon glyph, falling back to 'x'.
%sel(%Lt, %Sx(Genre),Ï, %Sx(Album),Î, %Sx(Artist),s, x)
```

Use it in place of long `%?if(a)<...|%?if(b)<...|...>>` chains that test the
*same* subject over and over: `%sel` names the subject once and stops at the
first match.

> **What `%sel` cannot do:** its values are evaluated for their *text*. Tags that
> act by side effect rather than returning text — notably `%Vd` / `%VI`
> (enable a viewport) — do **not** work as `%sel` values. Keep viewport-selection
> logic (`%?if(mode,=,x)<%Vd(A)|%Vd(B)>`) as ordinary conditionals.

---

## String and arithmetic helpers

### `%sl(text)` — string length

Number of characters (not bytes) in `text`.

```
%?if(%sl(%it), >, 20)<...long title layout...|...short title layout...>
```

### `%sf(haystack, needle)` — find substring

0-based character index of the first occurrence of `needle` in `haystack`, or
`-1` if not found.

```
%?if(%sf(%it, -), >=, 0)<...title contains a hyphen...>
```

### `%pd(n, text)` — pad or truncate to n columns

Returns `text` padded with trailing spaces, or truncated, to exactly `n`
characters — useful for lining up columns in a monospaced layout.

```
%pd(8, %ia): %it
```

### `%trm(text, chars)` — strip characters from both ends

Returns `text` with every character in `chars` removed from its start and its
end. Characters in the middle are left alone, and `chars` may hold any
characters, not only ASCII ones.

```
%trm(%LT,[])                  # "[All Tracks]" draws as "All Tracks"
```

### `%ma(a, op, b)` — integer arithmetic

Evaluates `a op b`, where `op` is one of `+ - * / %` (division and remainder by
zero yield 0). `a` and `b` may be numbers or tags.

```
%ma(%Vw, /, 2)                # half the current viewport width
```

---

## Widgets and indicators

### `%Sb(bars[, align[, radius[, gap[, peak[, peakcolour[, segment[, segmentgap]]]]]]])` — spectrum analyser

Draws an audio spectrum analyser filling the current viewport. `bars` is the
number of bands, 1–8 (values outside that range are clamped).

`align` chooses the layout. Left out, the bars grow up from the bottom with
bass on the left and treble on the right. The two alternatives are:

- `center` grows each bar from the middle of the viewport instead of up from
  the bottom.
- `radiate` opens the meter out from the middle: bass at the centre running to
  treble at both edges, and the bars growing from the midline. The left half is
  fed from the left channel and the right half from the right, so the two sides
  only match while the mix does — on a centre-panned track it will look
  mirrored. It lays the band table out twice, so `bars` counts the bands on
  *each* side and `%Sb(8, radiate)` is sixteen columns wide.

`radius` rounds the corners of each bar; 0, the default, leaves them square.
There is no upper limit — the radius is fitted to the bar being drawn, so a
short bar rounds less than a tall one.

`gap` is the spacing between bars in pixels. It defaults to 1, or to 0 for a
single bar that is not radiating; `0` butts the bars together into a solid
block. The bars share out whatever width is left after the
gaps, so a wider gap means narrower bars rather than a narrower meter.

`peak` gives each bar a falling peak cap, `peak` pixels thick. Left out, or 0,
there are no caps. The cap marks the highest the bar has reached lately: it
rides the bar up, holds there for half a second, then floats down, gathering
speed as it falls, until the bar catches it again. 2 or 3 pixels suits most
meters; a cap taller than the viewport is trimmed to fit.

`peakcolour` is what the caps are drawn in, as `rrggbb` or any of the colour
forms `%Vf` takes. Left out they use the viewport foreground, the same as the
bars — still visible, because a falling cap floats in a gap above its bar, but
without the contrast a colour gives. Like every other skin colour it follows
the dynamic-colour palette; write it `!rrggbb` to pin it.

Caps work under every alignment. A centred or radiating bar grows from the
midline in both directions, so it gets two caps, mirrored — and a rounded bar's
caps are rounded to match, the radius fitted to the cap the same way it is
fitted to a short bar.

`segment` breaks each bar into segments `segment` pixels tall, with
`segmentgap` pixels between them (1 if left out). Left out, or 0, the bars are
continuous. A bar shows whole segments only, as many as its level rounds to,
and never none. The segments count up from the bottom, or out from the middle
for `center` and `radiate`, so every bar's top lands on a segment boundary.
Caps snap to the same grid: a cap fills whole segments, as many as `peak`
pixels reaches into, so it is never sliced by a gap. The gaps are not drawn,
so whatever is behind the viewport shows through them.

Arguments are positional, so reaching a later one means writing the earlier
ones. Give them as `-` to keep the default:

```
%V(20,40,120,60,-)%Sb(7)
%V(20,40,120,60,-)%Sb(5, center)
%V(20,40,120,60,-)%Sb(5, center, 2)
%V(20,40,120,60,-)%Sb(8, -, -, 0)     # no gaps, square corners, from the bottom
%V(20,40,160,60,-)%Sb(6, radiate, 2)  # 12 columns opening out from the middle
%V(20,40,120,60,-)%Sb(8, -, 3, 1, 2)  # 2px caps, in the viewport foreground
%V(20,40,120,60,-)%Sb(8, -, 3, 1, 2, FF6600)   # the same caps, in orange
%V(20,40,120,60,-)%Sb(5, center, 1, -, 3, 80D0FF)  # centred, a cap each end
%V(20,40,120,60,-)%Sb(8, -, -, -, -, -, 2)       # 2px segments, 1px apart
%V(20,40,120,60,-)%Sb(8, -, -, -, 2, FF6600, 2, 1)  # the same, with orange caps
```

### `%bsp` — sleep timer remaining, as a percentage

How much of the sleep timer is left, from 100 when it starts down towards 0, as
a bare number for `%ma` and comparisons. It is a share of the length the timer
was started with, whether from the setting, a shortcut or the context menu, and
it goes back to 100 when a keypress restarts the timer. It is empty when no
timer is running, as `%bs` is, including while the player is set to pause at
the end of a chapter. It rounds up, so it reads 0 only in the timer's last
second.

As a conditional it divides the percentage into equal parts, lowest first, so
the last branch is the one showing when the timer starts. With no timer running
it also takes the last branch, so test `%?bs` first to tell the two apart:

```
%?bs<%?bsp<%xd(Sleep,1)|%xd(Sleep,2)|%xd(Sleep,3)|%xd(Sleep,4)>|%xd(SleepOff)>
```

### `%prb` / `%pbp` — the audiobook's time left, and how much is heard

`%prb` is the time left in the whole audiobook that is playing, at Spoken Word
Speed, written as `%pr` writes a track's. `%pbp` is how much of the book has
been heard, from 0 to 100, as a bare number for `%ma` and comparisons; it
rounds down, so it reads 100 only at the very end. Both count every track of
the book, in the order the Audiobooks screens play it.

Both are empty for music, podcasts and anything else that is not an
audiobook, and while the library is too large to hold in memory, so test
`%?prb` before showing either. As a conditional `%pbp` divides the book into
equal parts, lowest first:

```
%?prb<%prb left in the book|%pr left>
%?prb<%?pbp<%xd(Book,1)|%xd(Book,2)|%xd(Book,3)|%xd(Book,4)>>
```

### `%ms` — scrubbing

Non-empty (`"s"`) while the owner is scrubbing: a Now Playing button set to
**Scrub** has been pressed and the wheel moves the play position instead of
the volume. Select, Menu, Left, Right or five seconds untouched end it.
While it is set, `%pb`, `%pc` and `%pr` already show where the wheel has got
to, so a theme needs it only to draw scrubbing differently, as Apple's
firmware swaps the progress bar for a scrubber:

```
%?ms<%xd(Scrubber)|%xd(Bar)>%pb(10,200,300,8)
```

### `%Bt` — Bluetooth

Bluetooth's state as a number: `0` off, `1` on with nothing connected, `2`
connected, `3` streaming to the device, `4` searching for devices. As a
conditional it picks the branch one past the number, so `%?Bt<…|…|…|…|…>`
takes five branches in that order. It is `0` on a player without Bluetooth,
so a theme for several players can carry it. The first four numbers are the
ones the earlier H2 Bluetooth builds used, so their themes still work.

```
%?Bt<|%xd(BtOn)|%xd(BtLinked)|%xd(BtLinked)|%xd(BtSearch)>
```

### `%tP(x, y, width, height[, image][, vertical][, ruler, N][, scale, image])` — the radio's station marks

On the `.fms`, a mark at each station across the box, placed by its
frequency on the 87.5–108.0 band, as `%pb` places the needle. With no image
each mark is a one-pixel line across the box in the foreground colour.
With the label of an `%xl` image, its first frame is centred on each
station, and a second frame, if it has one, marks the station tuned. It
draws nothing on any other screen.

Words after the box, in any order and with or without an image, change
where the marks go:

- `vertical` runs the band up the box, low frequencies at the bottom, as a
  vertical `%pb` fills, and each line mark runs across the box's width.
- `ruler, N` is for a scale that moves past a fixed needle: the needle is
  the middle of the box, and each station sits N pixels per MHz from it,
  so the marks move as the wheel turns and are cut off at the box's ends.
  With `vertical` too, higher frequencies are above the middle.
- `scale, image` goes with `ruler`: the label of an `%xl` image that
  scrolls under the marks, drawn first so the marks sit on it. Draw it as
  the band at N pixels per MHz, with half the box's length added before
  87.5 and after 108.0, so either end can reach the middle: at 40 pixels
  per MHz in a box 280 wide, 820 + 280 = 1100 pixels. Vertical, it runs
  from half a box above 108.0 at the top to half a box below 87.5. It is
  only as tall as the box, or as wide when vertical, and its first frame is
  used.

`%pb` clears its box each time the needle moves, so put `%tP` after the
`%pb` it marks, in the same viewport, and it is drawn again with it. A
ruler's marks move with every turn, so without a scale they need a `%pb`
under them too, or the old marks stay behind: `noborder,nofill` clears its
box and draws nothing else. A scale covers the box each time, and needs
none.

```
%V(5,140,230,38,-)%Vf(vivid>60:ffffff)
%pb(0,0,228,38,nobar,noborder,slider,needle)%tP(1,0,228,3)
```

A slide-rule dial whose needle runs up a 100-pixel box; a ruler showing
10 MHz across 200 pixels; and the same ruler over a scale image, 610
pixels wide (20.5 MHz at 20 pixels, plus 200):

```
%pb(0,0,12,100,vertical,nobar,noborder,slider,needle)%tP(0,0,12,100,vertical)
%pb(0,0,200,8,noborder,nofill)%tP(0,0,200,8,ruler,20)
%xl(Scale,scale.bmp,0,0)
%tP(0,0,200,8,ruler,20,scale,Scale)
```

### `%Qkt`, `%Qkl`, `%Qkr`, `%Qkb` — the button for each quickscreen side

On a player whose quickscreen sides are buttons rather than the click
wheel's edges, the button that works the top, left, right or bottom side:
`0` none (every iPod), `1` Back, `2` Menu, `3` Previous, `4` Next. As a
conditional it picks the branch one past the number, so a theme can show the
button's icon where an iPod would show the side's direction:

```
%?Qkt<%xd(ArrowUp)|%xd(Back)|%xd(Menu)|%xd(Prev)|%xd(Next)>
```

### `%lb` — background index building

Non-empty (`"b"`) while any of three background passes is running — the music
database, the album-art thumbnail cache, or the document/image index —
otherwise empty. Any of them can be why the player feels slow, so they share
one indicator. Use it as a conditional to show a "busy" glyph:

```
%?lb<...building indicator...>
```

It stays empty while **Show Background Tasks** is off. That setting is on by
default, in `Settings > Appearance > Interface Elements > Activity Indicators`
with the two below.

### `%lw` — foreground work in progress

Non-empty (`"w"`) while the UI is busy with something the user did ask for and
is waiting on: the file browser waiting for a directory-cache scan, the database
browser exporting or importing modifications. Where `%lb` means "something is
happening behind your back", `%lw` means "the thing you just asked for is still
going".

```
%?lw<...busy...>
```

It stays empty while **Show Working** is off; that is on by default. The
standard `%lh` disk indicator likewise needs **Show Disk Activity**, which is
off by default.

### `%la` — animated spinner frame

A frame index. Combine it with a conditional that lists the frames; `%la` cycles
through however many you provide, so the spinner animates through ordinary
refreshes:

```
%?la<Ð|Ñ|Ò|Ó>        # a 4-frame spinner
```

Best placed in a viewport that is only shown while something is loading.

**One revolution a second.** The gap between frames is a second divided by
however many you provide, so a four-frame spinner steps four times a second and
a twenty-frame one twenty times. Both come round in exactly a second, as does
any frame count that divides 100 — 2, 4, 5, 10, 20, 25, 50. Anything else falls
a little short, and past about 25 it shows: 30 frames turn in 0.9s, 60 in 0.6s.
Pick a divisor of 100 and the frame count changes how finely the turn is
divided, not how fast it turns.

**Short frames are skipped, not queued.** A frame shorter than the screen's
repaint interval may never be shown, and the status bar repaints slowest. Keep
a spinner whose frames are all distinct, such as an ASCII one, to a handful of
frames; many frames that differ only slightly lose nothing visible.

If a frame is a literal `|`, escape it as `%|` — a bare one ends the branch:

```
%?la<%||/|-|\>       # an ASCII spinner: | / - \
```

---

## List rows

Tags for a skinned list: `%La`, `%Ld` and `%Lb`'s fifth argument draw cover
art in the rows, and `%Lk`, `%Lp`, `%Ls`, `%Lz`, `%Lv`, `%Lr` and `%LP` say
what a row is, beyond the text and icon `%LT` and `%LI` give. Those seven take
`%LT`'s arguments: an offset to ask about another row, and `nowrap`.

### `%La(offset[, nowrap][, radius][, filters])` — list-item album art

Album art for a menu/list row, alongside the standard `%LT` list text and `%LI`
list icon. `offset` selects the row relative to the one being drawn (0 = that
row); it defaults to 0. Pass `nowrap` to stop the offset wrapping around the
ends of the list.

A third argument rounds the cover's corners, in pixels, the way `%Cl`'s eighth
does — anti-aliased, and blended with the row's background. Above **32** the
skin fails to load. A radius too large for the cover that turns up is dropped
and that cover keeps square corners.

**It only draws inside a skinned list's row layout** — a `%Vl(label, …)`
viewport belonging to a `%Lb(label, …)` list, which is the same context `%LT`
and `%LI` need. It is not a `%Vi` (UI viewport) tag, and it draws nothing
outside a row layout. The taller row an art list needs is `%Lb`'s fifth
argument (below); see §5 of [`theme-guide.md`](theme-guide.md) for the whole
arrangement.

**The size follows the viewport.** The cover is drawn at the largest cached
size that fits inside the `%Vl` holding it, 1:1 and never scaled, so a viewport
smaller than the art leaves it cropped and one larger leaves a gap. The cache
offers rows one size, **44×44** — nothing above 64 pixels is offered to a row at
all — so make the viewport 44×44 and the cover fills it.

A fourth argument filters the cover, with the same names `%Cl` takes and the
same `+` joining them, minus `blur`, `reflect` and `angle`. An unrecognised name fails the skin at
load rather than quietly drawing nothing.

**The adaptive filters are refused here.** `scrim` is not available at all;
`lighter` and `darker` are, but only with an amount written — `darker30`, not a
bare `darker`. Either mistake fails the skin at load and names itself, the same
way a misspelt filter does.

```
%La(0)                  # album art of the current list row
%La(0, -, 6)            # the same, with 6px rounded corners
%La(0, -, -, bw)        # greyed, square corners
%La(0, -, 6, bw+dither) # both, and dithered after the levels change
```

The chain is the row config's, so two `%Lb` layouts can treat their covers
differently, and neither reaches the carousel, the now-playing screen or the
colours derived from the album. What it costs is a cache slot per treatment:
the browser keeps eight, and covers drawn two ways occupy two apiece.

**It is the whole cover or nothing.** To treat one *row* differently — the
selected one, say — blend over it instead: a tinted `%dr` in the same viewport,
written after the `%La`:

```
%Vl(PlainRows,0,1,44,44,-)
%?La<%La%?Lc<|%dr(0,0,44,44,000000,-,6)>|>
```

That dims every cover except the selected row's, which is the cover equivalent
of the usual `%?Lc<…>` text colour swap. The opacity is doing the work, not
just setting the depth: a *tinted* `%dr` is held back until after the artwork
has been drawn, while an opaque one draws where you wrote it and the cover
lands on top. Keep it in the artwork's own viewport, and give it an explicit
colour — `-` takes the foreground the viewport was declared with, not one a
later `%Vf` set (see [`%dr`](#changed-behaviour-dr-opacity-and-rounded-corners)).
If the cover is
rounded, give the `%dr` the same radius or the tint squares the corners off
again.

### `%Ld` — does the list on screen draw art rows

True while the list on screen draws art rows, each kind behind its own switch
in `Settings > Appearance > Interface Elements > Art Rows`:

- a database album or artist list — **Album Art Rows**, **Artist Art Rows**;
- an audiobook book or author list — **Audiobook Art Rows**, **Author Art
  Rows**;
- the Audiobooks shelf — **Audiobook Art Rows**.

`%?La` is true on the same lists. `%Ld` takes no arguments, and unlike `%?La`
it answers before any row has been drawn — so it works in status-bar chrome, on
a tiled list, and as the test on a conditional that picks a row config:

```
%?Ld<%Lb(Covers,300,66)|%Lb(Rows,300,30)>
```

**Use it for that last one.** `%?La` cannot choose a `%Lb`: it can only answer
once a `%Lb` has rendered, so a skin gated on it never picks either branch and
the list draws no text at all.

Inside a row the two agree, and there `%?La` reads better.

For a second row *height* you do not need this tag: that is `%Lb`'s fifth
argument, below.

### `%Lb(label, width, height[, tile][, art height])` — art row height

A change to the standard `%Lb`: a fifth argument is the row pitch for a list
that draws art. Leave it out and `%Lb` behaves as on stock Rockbox.

```
%Lb(Rows,300,30)          # 30px rows, always
%Lb(Rows,300,30,-,46)     # 30px rows, 46px on an art list
%Lb(Grid,100,90,tile)     # a cover grid, unchanged
```

Write the tile argument as `-` to reach past it.

Leave it out and the height comes from `database art row height` in the theme
`.cfg` instead — one value for every art list on the player, rather than one per
row config.

**It must not be less than the ordinary height.** Equal is fine; set it lower
and the list stops counting as an art list: `%?La` goes false and your art
branch never draws.

### `%Lk` — what kind of row this is

A number saying what choosing the row does:

| Value | Kind | For example |
|---|---|---|
| `0` | plain: the list says nothing more | any list not listed below |
| `1` | menu: opens another menu | Sound Settings, and Artist or Tracks by in the database |
| `2` | toggle: an on/off setting | Shuffle |
| `3` | setting: a choice or a number | Repeat, Volume Limit |
| `4` | action: does something, or goes somewhere | the main menu's entries, a context menu's, Reset Settings |
| `5` | command: a library list's own row | [Random], [Shuffle Albums], [Resume], [All Tracks], the values a tagnavi `%header_all` or `%header_untagged` level lists |
| `6` | container: a library item that lists its contents | an artist, album, genre, book or folder |
| `7` | track: something that plays | a database track, a playlist entry, an audio file, a chapter |
| `8` | file: any other file | an image, a text file, a playlist file |
| `9` | option: never comes up in this build | a setting's values, a theme option's and a button's actions are chosen from a card, not a list |
| `10` | custom: one of the player owner's own views, from `tagnavi_custom.config` | its row in Custom menu, or on the main menu |
| `11` | custom menu: opens one of the owner's own menus | Custom menu, and a menu written inside it |

The menus, the settings, the database and file browsers, the playlist viewer,
the equalizer's band lists, chapter lists, the
Audiobooks shelf and Featured Artists all answer. Every other list's rows are `0`. The numbers never change;
a new kind is given the next one.

Compare it with `%if` or `%sel`:

```
%?if(%Lk,=,1)<...draw a chevron...|>
%sel(%Lk,2,%Lv,3,%Lv)                 # a setting's value, where it has one
```

In a conditional the branches start at `1`, and plain takes the last:
`%?Lk<menu|toggle|setting|action|command|container|track|file|option|custom|custom menu|plain>`.

The owner names their own rows, so a skin cannot recognise them by `%LT`;
`10` and `11` are how to give them an icon.

### `%Lp` — the row's number among the tracks

The row's place among the list's track rows, from `1`, and empty on any other
row. A list whose tracks carry their own numbers gives those instead: in Videos,
a show's seasons and a season's episodes show their own. A list's [Random] or [Resume] row does not shift the numbers, nor does a
folder or an image among a folder's files. On an album whose tracks are on
more than one disc, it starts again at `1` on each; [`%Ls`](#ls--the-rows-disc)
says which disc.

```
%?Lp<%Lp|>                     # numbers on tracks, nothing elsewhere
%?if(%Lp,>,99)<...narrow digits...>
```

### `%Ls` — the row's disc

The disc a track row is on, on an album, book or show whose tracks are on
more than one disc. Empty on every other row and list, and on a track that
names no disc.

```
%?Ls<%Ls->%Lp                  # 1-1 ... 1-12, 2-1 ...
```

An album tagged disc 2 of 2 with no disc 1 in the library is one disc here.
Leave room for it: `12-12` is more than twice as wide as `12`. Draw these
from the left rather than centred, or `2-9` and `2-10` sit a digit apart and
the hyphens do not line up.

### `%Lz` — a track row's length

The length of the track a row stands for, `m:ss` or `h:mm:ss`, on any list of
tracks in the library. Empty on every other row, on a track the database has
no length for, and in the file browser.

```
%?Lz<%Lz|>                     # 3:42 beside each track
```

### `%Lv` — a setting row's value

The current value of a toggle or setting row, as that setting's own screen
words it: "On", "All", "-6 dB". Empty on every other row, and on a setting
that names a file.

### `%Lr` — how far along a row is

How far a number setting's value is from its least to its greatest, from `0`
to `100`: Volume, Bass, Sleep Timer and the like. A setting picked from a
list of numbers, such as Maximum Results, counts by its place in the list, so
each step moves it the same distance. A value that is a word reads empty --
Sleep Timer at Off, Playback Frequency at Auto -- though it still counts as a
step, so the numbers either side of it keep their places. Toggles and choices
read empty.

On a podcast episode, a book's chapter, a book of one file in Audiobooks, and
the books on Audiobooks' In Progress and Finished shelves and on the Books
shelf, it is how far through: `0` not started, `100` heard or read to the
end. A book in several files reads empty
on its own row and gives the figure on each of its chapters. Every other row
reads empty, so `%?Lr<…|…>` asks "is this a number or a place", and
`%Lk` tells the two apart: a setting is `3`.

```
%?Lr<%Lr%%|>                                # "40%" on a number row
%sel(%ma(%Lr,/,34),0,low,1,mid,2,high)       # three bands
```

### `%LP` — is this row playing

True on the row that is playing now: in the playlist viewer, a database track
list and the file browser.

```
%?LP<* |>%LT
```

---

### `%Lm` — is this row ticked

A list can be put into selecting mode from a row's context menu (Select...),
and its rows ticked to act on together. `%Lm` is `m` on a ticked row, `u` on
one that could be, and empty on a row that cannot be ticked ([All Tracks],
[Random]) and on every list that is not selecting. So `%?Lm` asks whether to
draw a mark at all, and `%if(%Lm,=,m)` which one:

```
%?Lm<%?if(%Lm,=,m)<×|Ö>|%LI>
```

A skin that uses `%Lm` anywhere draws the marks itself. Every other skin gets
`[x] ` or `[ ] ` in front of the row's text while it is selecting, which also
means a comparison of `%LT` with a row's name does not match then.

---

### `%LH([field])` — the list's header

What an album's track list says about the album, for a header above it. Bare,
`%LH` is the kind of header the list has: `album` on an album's tracks in the
library, `book` on a book's chapters in Audiobooks, `show` on a show's
episodes in Podcasts, and empty everywhere else. Choose the layout with
`%?if(%LH,=,album)<…>`; a skin that tests for `album` alone shows no header
over books and shows.

With a word it gives one field:

| Field | |
|---|---|
| `name` | the album, book or show |
| `artist` | its album artist, which is a book's author; empty where several albums share the name |
| `year` | empty when untagged |
| `genre` | the genre every track in the list names; empty when they differ or any is untagged |
| `tracks` | the tracks this list shows: chapters, episodes |
| `length` | their total, `m:ss` or `h:mm:ss` |
| `discs` | the highest disc number, where the tracks are on more than one disc and [`%Ls`](#ls--the-rows-disc) numbers them; empty otherwise. For choosing a `%Lb` row layout with room for `2-1` |
| `art` | draws the cover in the middle of the viewport; `%LH(art, 6)` rounds its corners, as `%La` does a row's |

A word it does not know fails the skin. A skin that uses `%LH` anywhere draws
its own header; any other skin gets the year in an album's list title instead,
as `Abbey Road (1969)`. The header needs the database in RAM, and is empty
until it is.

Give the shorter list its own `%Vi` and switch to it, as for episode notes:

```
%Vi(album,10,114,300,120,-)
...
%?if(%LH,=,album)<%Vd(AlbumHead)%VI(album)>
...
%Vl(AlbumHead,16,45,60,60,-)
%LH(art,6)
%Vl(AlbumHead,84,46,220,20,-)
%s%LH(name)
```

### `%LB(x, y, width, height, thumb)` — a scroll bar's thumb

A change to the standard `%LB`: with `thumb` among its options it draws a scroll
bar's thumb, as long as the share of the list on screen and placed at the
first row showing, in the viewport's foreground colour. Without it `%LB` is a
bar filled to the selected row, as on stock Rockbox. A vertical thumb runs
top to bottom; `invert` turns it over. In a long list the thumb stays a
sixteenth of the screen's height, or half the bar if that is less, and still
reaches the bar's ends at the top and bottom of the list.

```
%V(312,20,8,220,-)%Vf(accent<50:3c8cde)
%?LB<%LB(0,0,8,220,vertical,noborder,thumb)>
```

With a border the thumb sits in a 1px outline; with `noborder` it fills the
box, and the rest of the box is cleared to the backdrop. Put the track in the
`%VB` layer and it shows through. For shading, draw narrower thumbs over a
wider one in viewports of their own, each with its own colour; they keep
step.

`%?LB` is true while the list runs past the screen, and it has the answer
before the rows draw, so it can choose a row layout: narrower rows only while
the bar shows.

```
%?LB<%Lb(RowsN,312,24)|%Lb(Rows,320,24)>
```

While the bar shows beside rows narrower than the list's `%Vi`, the list
leaves the strip right of its rows to the skin, so a bar drawn there does not
flicker as the list moves.

To follow the Scroll Bar setting, read it with `%?St(scrollbar)<off|left|right>`.
A theme that draws its own bar sets `scrollbar:` in its `.cfg` to the default it
wants.

---

## Changed behaviour: `%Cl` album art filters, rounded corners and names

```
%Cl(x, y, maxwidth, maxheight [, xalign] [, yalign] [, filters] [, radius] [, label])
```

A seventh argument filters the artwork before `%Cd` draws it, an eighth rounds
its corners, and a ninth names it so a `%Cd` can say which artwork it means.
Leave them out and `%Cl` behaves exactly as it always has.

`filters` is one or more names joined by `+`, each optionally carrying an amount
written straight after the name. **No spaces anywhere in the chain.** An
unrecognised name is a parse error, so a typo fails when the theme loads rather
than quietly drawing nothing.

```
%Cl(0,0,320,240,c,c,blur)
%Cl(0,0,320,240,c,c,blur12+darker)
%Cl(0,0,320,240,c,c,blur8+bw+darker30)
%Cl(10,10,100,100,c,c,hue180+saturate40)
%Cl(10,10,100,100,c,c,bw+reduce3+dither)
%Cl(0,0,320,240,c,c,blur6+scrim)
```

| Name | Amount | Default | Effect |
|---|---|---|---|
| `invert` | — | — | Complement every channel |
| `brightness` | −100…100 | required | Toward white or black |
| `lighter` | 0…300 | adaptive | Scale every channel up — see below |
| `darker` | 0…100 | adaptive | Scale every channel down — see below |
| `scrim` | — | — | Bring the highlights down until the text over them reads — see below. `scrim:rrggbb` names that text's colour |
| `contrast` | −100…100 | required | Away from or toward mid-grey |
| `reduce` | 2…256 | `4` | Posterise to n levels per channel |
| `bw` | 0…100 | `100` | Toward greyscale |
| `saturate` | −100…100 | required | `saturate-100` is `bw` |
| `hue` | 0…359 | required | Rotate hue, in degrees |
| `dither` | — | — | Ordered 8×8 Bayer |
| `pixellate` | 2…64 | `8` | Block average, block edge in pixels |
| `blur` | 1…16 | `4` | Softness, but see below |
| `reflect` | 1…100 | `15` | The cover's reflection under it — see [A reflection](#a-reflection) |
| `angle` | −60…60 | `25` | The cover turned in perspective — see [A turned cover](#a-turned-cover) |

Eight filters per chain. An amount outside its range is a parse error, so the
skin fails to load rather than drawing something you did not ask for.

**`blur`'s amount is not a pixel count.** A blurring `%Cl` shrinks the cover
before it works on it, and the amount is the blur window on that shrunken copy —
so what you see is the amount multiplied by however far it was shrunk, which
depends on the size of the box. Treat it as a dial rather than a measurement:
`blur8` is twice as soft as `blur4` in any box, and the same amount reads softer
in a large box than a small one.

**`lighter` and `darker` scale, they do not slide.** The amount is a percentage
of what the picture already is, not a distance toward an end of the scale:
`lighter50` is half as bright again, `lighter200` three times as bright, and only
`darker100` — a scale of zero — reaches an end. For the sliding kind, use
`brightness`.

**With no amount they adapt to the artwork**, each holding to a fixed target and
moving one way only, so a cover already past it is left alone rather than dragged
back. `darker` measures the picture's brightest band rather than its average,
because that is the band text has to be read against.

**`scrim` brings down only what the text over it cannot read against.** It is
the one filter that reads something outside the picture: the colour that text will be drawn in,
which is the theme's foreground — or the album's accent, while dynamic colours
are running. If your text is drawn in a pinned colour instead, such as
`%Vf(!ffffff)`, name it: `scrim:ffffff`. Four things follow.

- **It caps the highlights and leaves the rest.** Anything bright enough to
  crowd the text is brought down until the text reads over it at 4.5:1; darker
  parts of the picture are untouched. A bright colour keeps its colour and
  loses only brightness, so white comes out a mid grey while a vivid orange
  stays orange.
- **It only ever darkens.** Facing dark text it does nothing at all.
- **A cover already clear of the text is left as it is.**
- **On a chain without `blur` it is cut once.** A scrim is cut for one text
  colour, and the palette can move without the artwork changing — turning dynamic
  colours on, or the album's colours arriving a moment after the first draw. Only
  a blurring chain renders from an untouched source and can be cut again; an
  in-place chain has already rewritten the buffered cover, and keeps the scrim it
  has until the cover is loaded afresh — which is the next album, not the next
  track, since one buffered cover serves every track of a record. Adding `blur1`
  to the chain is enough to make it re-cuttable, at the cost of a little
  softness.

**Order in the chain does not decide order of execution.** Stages always run
spatial → colour → levels → dither, whatever order you wrote them in; within a
stage, declaration order is honoured. So `bw+invert` and `invert+bw` differ, but
`blur+bw` and `bw+blur` do not.

**Cost is per stage used, not per filter named.** All the levels filters fold
into one lookup table and all the colour ones into one matrix, so
`invert+brightness20+reduce4` costs what `invert` alone costs. `blur` is the
cheapest chain that touches every pixel, not the dearest, because it works on a
decimated copy and the later stages fold into its upscale.

Four things worth knowing before building a theme around it:

- **The work happens once per cover**, not per frame, so a blurred backdrop is
  free to draw. It runs when the artwork is loaded and is cached until it is
  loaded again — which is once for a whole album, since one buffered cover
  serves every track of a record. Skipping within an album costs nothing.
- **Several `%Cl` per skin are fine**, and a blurred backdrop with a crisp
  cover in front of it is what they are for. What costs memory is the artwork
  **size**, not the tag — see the next section.
- **Dynamic colours read the unfiltered art**, so a `bw` chain greys the artwork
  you draw and leaves the derived colours alone. The palette describes the
  album, not your treatment of it.
- **A chain without `blur` costs a buffered cover of its own.** It filters
  that cover in place, so it shares it only with `%Cl` tags of the same size
  and the same chain. Each different treatment counts as another size against
  the limit in the next section.

### Rounded corners

The eighth argument rounds the artwork's corners, in pixels, and smooths them:

```
%Cl(0,0,160,160,c,c,-,12)        # 12px corners, no filtering
%Cl(0,0,160,160,c,c,darker20,16) # both
```

`0`, or leaving it out, gives the square corners artwork has always had. The
radius is clamped to half the shorter side of the **box**, and refused above
**32**. Arguments are positional, so reaching it without filtering means
writing the filter chain as `-`.

Three things follow from how it is drawn:

- **The corners blend with whatever is beneath the artwork**, rather than
  being knocked back to a colour. Put the art over a `%VB` backdrop and the
  curve lands on the backdrop; put it over a panel and it lands on the panel.
- **Only the corners cost anything.** The straight part of the picture is
  still a plain blit, so a 16px radius blends 1024 pixels whatever size the
  cover is.
- **Artwork smaller than the box keeps square corners.** The radius is cut for
  the box, and a cover too small to carry that curve falls back rather than
  wearing one meant for something bigger.

### Naming artwork, and what more than one costs

```
%Cl(80,0,240,240,c,c,blur8,-,blurred)   # named 'blurred'
%Cl(80,0,240,240,c,c,-,-,cover)         # named 'cover'
...
%Cd(blurred)
%Cd(cover)
```

The ninth argument names an artwork; `%Cd(name)` draws that one. A bare `%Cd`
draws the nearest `%Cl` **above it**, so `%Cl(a)%Cd%Cl(b)%Cd` draws a then b
and a skin with a single `%Cl` behaves exactly as it always has. Names are
unique within a file, and a `%Cl` has to come before the `%Cd` that uses it.
Arguments are positional, so reaching the name means writing the filter chain
and radius as `-`.

**What costs memory is the artwork size, not the tag.** The player buffers a
cover at each size a skin asks for, for every track it has buffered ahead —
that is why there are only **two** sizes to go round. They are claimed by
dimension and shared, so two `%Cl` describing the same box cost one buffered
cover between them, and drawing one artwork in three viewports costs nothing
extra. Only a new size spends a slot; ask for a third and it draws nothing,
while everything else carries on.

Two things that follow:

- **Names are local to one file.** A `.sbs` cannot draw a `%Cl` the `.wps`
  declared — declare one in each and let the matching size do the sharing.
  The *pixels* cross the boundary; the name does not.
- **A blurred `%Cl` always counts as its own size**, because it claims a
  decimated source.

### Showing part of an artwork

```
%Cd([name] [, x, y, width, height])
```

The four optional arguments are a **window**: a rectangle of the viewport to
reveal instead of the whole art box. All four or none.

The rectangle is in viewport coordinates — the same frame `%Cl`'s x and y are
in — and the artwork stays anchored where `%Cl` put it. So the window opens
onto the composition rather than onto the bitmap: move it and a different part
of the cover shows through. That is how one buffered cover serves several
cut-outs without spending a second size on each.

```
%Cl(80,0,240,240,c,c,blur1,-,blurred)%Cd(blurred,80,0,160,240)
%Cl(80,0,240,240,c,c,-,-,cover)%Cd(cover,240,0,80,240)
```

Both boxes are the same 240x240 at x=80, so `cover` shares whatever size a
240x240 artwork already has — including one the `.wps` asked for. The windows
then split the result: blurred across x=80–240, crisp across 240–320.

- **A window is clipped to the artwork**, so one that misses it draws nothing.
- **A corner radius rounds whatever rectangle is drawn**, so a window gets
  rounded corners of its own rather than the box's.
- **One `%Cd` per artwork per viewport.** A second in the same viewport
  replaces the first rather than drawing as well, which is how a repeated
  `%Cd` has always behaved. Give each window its own viewport.

### A reflection

```
%Cl(x, y, width, height, xalign, yalign, reflect[height][:strength])
```

`reflect` in the filter chain draws the cover's bottom rows upside down under
it, fading out towards their foot. **The box holds both**: the cover is fitted
into the top of it and the reflection takes the rest. `height` is the
reflection's height as a percentage of the cover's, `15` if you leave it out,
so a box 150 wide and 174 tall with `reflect16` holds a 150px cover and a
24px reflection under it.

```
%V(8,32,150,174,-)
%Cl(0,0,150,174,c,c,reflect16)%Cd
```

`:strength` is how opaque the reflection's top row is, `1` to `100`; leave it
out for `35`. It joins the rest of the chain like any filter, so
`darker20+reflect16:40` darkens the cover and reflects it.

- **The cover is fitted into its share of the box**, the box's height less the
  reflection. That share is the artwork size the player buffers, so to share
  one with another `%Cl` (see the next section), work it out from the cover:
  a 132px cover with a 20px reflection is a 152px box with `reflect15`.
- **A wide cover gets a shorter reflection**, and `yalign` places the cover
  and its reflection in the box together.
- **The fade blends with whatever the viewport clears to**, so it reaches the
  page colour however dynamic colours have set it, and draws nothing at all
  when there is no artwork.
- **A `%Cd` window shows the cover only**, without its reflection.

It reuses the cover's own pixels, so it costs no second artwork size.

**Deprecated:** `%Cd([name],-,-,-,-,reflect[,strength])`, in a viewport of
its own directly under the cover's, draws the reflection as tall as that
viewport, at the cover's x. Existing themes that use it still draw, but it
may be removed: move them to `reflect` in `%Cl`, and don't use it in a new
theme.

### A turned cover

```
%Cl(x, y, width, height, xalign, yalign, angle[degrees][+reflect...])
```

`angle` turns the cover about its upright axis, in perspective, as Cover
Flow turns the covers beside the middle one: the near edge grows taller, the
top and bottom edges slope, and a `reflect` hangs under the sloping bottom
edge. `degrees` is `1` to `60`, `25` if you leave it out; a positive angle
turns the right edge away, `angle-25` the left. A right-to-left language
mirrors it.

```
%V(8,26,132,167,-)
%Cl(0,0,132,167,l,t,angle25+reflect15)%Cd
```

- **The box holds the turned picture**, reflection included, and `xalign`
  and `yalign` place it there. The picture is the largest square cover whose
  turn fits: the box above, 132 wide, turns a 132px cover with a 145px near
  edge. At `angle25` a box as wide as the cover and 1.1 times as tall before
  the reflection fits it exactly; a larger angle needs a taller box.
- **It costs no art size of its own when it can borrow one.** It is drawn
  from the smallest cover another `%Cl` in either skin file already buffers
  at that size or larger, shrunk to fit, so a turned cover beside a larger
  menu cover takes nothing more. Only with none does it claim its own size;
  with no slot left either, it stretches the largest there is. A `%Cl` whose
  chain has colour filters borrows only from one with the same chain.
- **It blends with whatever the viewport clears to**, the edges smoothed
  into it, so dynamic colours and backdrops show around it.
- **A `%Cd` window clips the turned picture** to that part of the box.
- **It cannot take `blur` or a corner radius**; either fails the skin.

The turned picture is worked out once per cover and kept, about 2.5 bytes
for each pixel of the box, so a theme pays that for each turned `%Cl`.

## Changed behaviour: `%dr` opacity and rounded corners

```
%dr(x, y, width, height [, start_colour] [, end_colour] [, opacity] [, radius])
```

A seventh argument tints the rectangle instead of filling it: `opacity` runs
from `0` (invisible) to `15` (opaque), and leaving it out means opaque, so every
`%dr` you have already written behaves exactly as before.

Arguments are positional, so reaching the seventh means writing the two colours.
**Write the colour out; do not pass `-`.** A `-` means the foreground the
viewport was declared with: a `%Vf` on its own declaration line, and otherwise
the theme foreground — or, in a `.wps`, the colour of the `.sbs` `%Vi`. A `%Vf`
on a later line does not count. On a light-on-dark theme that can turn a scrim
into a white wash, which looks exactly like the blending being broken.
`checkwps --viewports` shows the colour each viewport was declared with.

### Where a tint has to go

A tint is invisible or wrong unless both of these hold.

**1. In a `%VB` viewport.** Drawn into the ordinary foreground layer, a tint
survives only until the first line of text crosses it, because every text line
repaints its own strip of background first. In the backdrop layer that same
repaint *restores* it, and text then blends into it.

The exception is a viewport nothing draws text into afterwards, which is what
makes the row-cover tint shown under `%La` work without `%VB`: that 44x44
viewport holds the cover and the tint and nothing else, and the row's text
lives in a viewport of its own beside it.

**2. In the same viewport as whatever it darkens.** A `%VB` viewport wipes its
own rectangle before drawing, so a tint given a viewport to itself has nothing
left underneath and comes out a solid block. Write it after the `%Cd` that draws
the art, in that viewport: tints are held back until the art has been drawn, so
the order you write is the order you see.

That makes the shape two viewports, not three — the art and its tints, then the
reveal, then the text:

```
%V(0,0,240,240,-)%VB%Cl(0,0,240,240,c,c)%Cd   # art into the backdrop
%dr(20,120,200,50,000000,-,8)                 # ~50% black scrim over it
%V(0,0,-,-,-)                                 # reveal the backdrop
%V(20,135,200,22,2)
Text that blends into the tint
```

The reveal has to come after everything painted into the backdrop, and the text
after the reveal.

### Limits and traps

- **Only *tinted* rectangles are held back until after the art.** An opaque
  `%dr` beside a `%Cd` draws where you wrote it and the cover lands on top,
  so it vanishes. Give an opaque one its own `%VB` viewport declared after the
  art's — that viewport clears its rectangle first, but if the rectangle fills
  it, nothing is lost.
- **Use an antialiased font for text over a tint**, or the point is lost: the
  blending happens at the glyph edges. A font converted with `convttf` is
  antialiased by default; one converted with `convbdf` is not.
- **Eight tints per viewport**; beyond that the extras are dropped.
- **A conditional in a `%VB` viewport that changes branch repaints the whole
  skin**, because what the old branch drew there cannot be taken back out any
  other way. That is free for something that changes with the track or after a
  timeout, and a full repaint every time for something that changes every
  second.
- **Gradients and opacity do not combine.** Give both an `end_colour` and an
  opacity and the tint uses the start colour.
- **A tint costs far more per pixel than a plain fill**, because it reads the
  screen as well as writing it. In the backdrop layer that is once per repaint
  rather than once per frame, but a full-screen tint is still noticeable when
  the screen does repaint.

### Rounded corners

An eighth argument rounds the corners, in pixels, and smooths them:

```
%dr(0,0,-,-,182b4a,-,-,8)     # opaque panel, 8px corners
%dr(0,0,-,-,000000,-,8,12)    # half-strength scrim, 12px corners
```

Radius `0`, or leaving it out, gives the square corners every `%dr` has always
had. A radius larger than half the shorter side is reduced to fit, so a square
box asking for half its own width comes out as a circle. Above **32** the skin
fails to load.

The corners are anti-aliased, blending with whatever is underneath, which is
where the two useful facts about them come from:

- **They cost about as much as a tint, but only over the corners.** The
  straight three-quarters of the panel is still a plain fill. A 12px radius
  blends 576 pixels however large the panel is.
- **What is underneath has to be there already.** In the ordinary foreground
  layer a rounded panel is drawn over whatever the viewport was cleared to; put
  it in a `%VB` viewport and the smooth edge lands on the backdrop, which is
  what makes it read as a panel floating over the artwork rather than a shape
  cut out of a flat colour.

**Gradients and a radius do not combine**, the same way gradients and opacity
do not: give both an `end_colour` and a radius and the rectangle is filled with
the start colour.

---

## Changed behaviour: fixed colours, `!rrggbb`

Every colour argument in a skin now accepts a **leading `!`**, which means
"leave this colour alone". Without it, dynamic colours move it.

```
%Vf(!e8c547)                  # this yellow, whatever is playing
%Vf(e8c547)                   # carried onto the album's palette
```

This matters because dynamic colours do not only remap the theme's own
foreground and background. Every other colour a skin spells out is *carried
over* as well: measured against the theme's pair, and rebuilt in the same
relationship to the album's, so a hand-picked accent keeps its role instead of
staying put while everything around it moves. That is usually what you want,
and `!` is how you say it is not — for a brand colour, a warning red, a logo
panel, or anything whose meaning is the specific colour.

It works on every argument that takes an `RRGGBB`:

```
%Vf(!182b4a)                  # viewport foreground
%Vb(!f5f5f5)                  # viewport background
%Vs(colour, !ff0000)          # text style colour
%Vg(!101820, !2a3a52, !ffffff) # gradient start, end and text
%dr(0,0,-,20,!ff0000)         # rectangle fill
```

Three things worth knowing:

- **A fixed foreground is inherited.** The tags that default to the viewport's
  foreground — `%dr`'s fill written as `-`, `%Vg`'s omitted text colour — pick
  up the mark along with the colour, so a `-` under a fixed `%Vf` is fixed too.
  The usual caveat about `-` still applies: it takes the foreground *as the
  parser saw it*, which is the one on the viewport's declaration line, not one
  a later `%Vf` set. Write the colour out if you are unsure.
- **`%Vf(-)` cannot be fixed.** The `-` form means "the theme's own
  foreground", and that is exactly the colour dynamic colours exist to change.
  To fix a colour you have to spell it out.
- **`!` is skin-only.** Colours in a `.cfg` — `foreground color`, `background
  color`, the line selector — are the theme's roles, and they do not take the
  prefix.

With `Settings > Appearance > Interface Colours > Dynamic Colours` off,
`!rrggbb` and `rrggbb` are the same colour; nothing is being remapped either
way.

---

## Palette colours: `accent`, `dominant` and `vivid`

Any colour argument that takes `rrggbb` also takes a word naming one of the
colours dynamic colours take from the album:

| Word | The album's |
|---|---|
| `accent` | text colour, picked to read on `dominant` |
| `dominant` | background colour |
| `vivid` | most colourful colour, whatever its role |

Use `accent` and `dominant` together, where the skin's background is the
album's: text in `accent` on a panel of `dominant` always reads. Use `vivid`
where the background is the skin's own, such as a progress bar over black: it
is the colour the cover is remembered by, where `accent` on a pale sleeve is
often a near-black that vanishes there.

### Tone: making a colour read on your background

Add `>NN` or `<NN` to keep a colour at tone `NN` or lighter, or at tone `NN`
or darker. **Tone** is lightness as the eye sees it, from 0 for black to 100
for white. A colour already within the bound is used as it is; one outside is
made lighter or darker just far enough, keeping its hue.

```
%Vf(vivid>50)                  # text over black: always readable
%Vl(Bar,60,214,200,6,-)%Vf(vivid>40)   # a progress bar over black
%dr(0,35,320,205,dominant<30)  # a panel white text always reads on
```

How readable two colours are together depends only on their tones, never on
their hues, so the bound to write follows from the background:

| On | Text | Bars, icons, fills |
|---|---|---|
| black (tone 0) | `>50` | `>40` |
| white (tone 100) | `<50` | `<60` |
| anything else | 50 apart from it | 40 apart from it |

`!ffffff` has tone 100 and `!000000` tone 0, so white text reads on
`dominant<50` and black text on `vivid>60`.

Text needs the larger gap. A yellow album shows the difference: on white,
`vivid<60` keeps a gold bar, while `vivid<50` text has to go olive. That is
the price of yellow text on white, so write the text in white or black there
and keep the album's colour for the bar.

An album with no colourful colour, such as a black-and-white sleeve, gives
`vivid` the lighter of its two colours for a `>` bound, the darker for a `<`,
and its `accent` with neither.

### Shade

Add `.NN` for a shade: the colour at `NN` percent of its brightness, mixed
toward black, from `0` to `100`, applied after any bound. It is how a second
tone of the same colour is written, such as the lower half of a glossy bar:

```
%Vl(Bar,60,214,200,6,-)%Vf(vivid>40)       # upper half
%pb(0,0,-,-,noborder)
%Vl(Bar,60,220,200,6,-)%Vf(vivid>40.75)    # lower half, a quarter darker
%pb(0,0,-,-,noborder)
```

### Mix

Add `~` with a target and an amount to mix the colour that far toward the
target, from `0` (unchanged) to `100` (the target), applied last. The target
is a word, or an `rrggbb` used exactly as written:

```
%Vf(accent~dominant40)      # 40 percent of the way to the album's background
%Vf(vivid<60~ffffff70)      # 70 percent of the way to white
```

`dominant` as a target is exactly the colour your skin's background becomes
under dynamic colours, so mixing toward it fades a colour into the page, such
as a reflection under a progress bar. Over a background you fixed with `!`, mix
toward that colour instead.

### With no album colours

Before anything has played, or with **Dynamic Colours** off, a word is the
theme's foreground colour (`dominant`: its background), bounded and shaded the
same way. Add `:rrggbb` to give a colour of your own instead, used exactly as
written, so the skin looks as designed until something plays:

```
%Vf(vivid>40:5ea8f0)
%Vf(vivid>40.75:2a7fd6)
```

The parts go in that order: word, bound, shade, mix, fallback. Like `!`, the
words are skin-only; a `.cfg` does not take them.

---

## Changed behaviour: the radio tags read the stations

The radio's stations are generated playlists, so on the `.fms` the radio
tags describe the tuner and its stations rather than a tuner chip:

| Tag | On the `.fms` |
|---|---|
| `%tf`, `%pb` | the needle's frequency, and its place on the band; `%pb(…, track)` is the track's progress instead |
| `%ta`, `%tb` | 87.5 and 108.0 |
| `%tr`, `%tl`, `%th` | how clearly the station comes in, growing as the needle nears it. As a number it is a made-up figure from 20 (between stations) to 65 (locked on), so `%tr dBuV` reads as a tuner's would; as a bar, its fill |
| `%tt` | a station is tuned in: within half a MHz its music plays under the static, and clear once the needle locks on it |
| `%tm` | never: the radio does not scan |
| `%ts` | the station tuned in is playing: the stereo light |
| `%Ti`, `%Tn`, `%Tf`, `%Tc` | the station tuned: its number, name and frequency, and how many there are. In `%Vp(n, ...)` they are the station `n` on from it, and a `%Vp` on the `.fms` has a row for each station, up to its height: ten rows of `%Vp(-3, ...)` list ten stations, the one tuned fourth |
| `%ty`, `%tz` | the station's name, and what it is playing as title - artist |
| `%tp`, `%tx` | always true |

The music tags (`%it`, `%ia`, `%C`, `%pr`, ...) read the track the station is
playing, as on Now Playing. For the track's progress bar as well as the
needle, add `track` to its options: `%pb(…, track)` is the track's progress
on any screen.

```
%pb(0,0,255,28,nobar,noborder,slider,needle)   # the needle
%pb(0,0,-,-,noborder,track)                     # the track playing
```

Between stations `%tt`, `%ts`, `%Ti`, `%Tn`, `%Tf`,
`%ty` and `%tz` are empty.

Outside the tuner, while a station is on, playing or paused, the same tags
read that station as if the needle were locked on it, so a `.sbs` can show
the radio: `%tt` is true, `%tf`, `%Ti`, `%Tn`, `%Tf`, `%Tc`, `%ty` and `%tz`
give the station, `%tr` is at its top and `%ts` lights while it plays.
`%pb` is the track's progress there, and `%tP` draws nothing. With no
station on they are empty.

`%St(force fm mono)` is always off, and `%Sx(Preset)` and `%Sx(Station:)`
are translated, so a theme made for a player with a tuner draws as it is.

## Changed behaviour: `%cs` screen numbers

`%cs` reports which screen is on, as a number, and this build has screens
upstream does not. The numbers never change; a new screen gets the next one.

| | | | |
|---|---|---|---|
| 0 unknown | 10 quickscreen | 20 track info | 30 lyrics |
| 1 main menu | 11 *reserved* | 21 USB | 31 playback report |
| 2 while playing | 12 option chooser | 22 album covers | 32 settings search |
| 3 *unused* | 13 playlist catalogue | 23 text viewer | 33 featured artists |
| 4 radio | 14 *unused* | 24 image viewer | 34 *unused* |
| 5 playlist viewer | 15 context menu | 25 folder picker | 35 file search |
| 6 settings | 16 system screen | 26 album charts | 36 playlist search |
| 7 files | 17 time and date | 27 documents | 37 listening progress |
| 8 database | 18 bookmarks | 28 images | 38 book shelf |
| 9 *unused* | 19 shortcuts | 29 search | 39 *unused* |
| 40 Arcade | 41 videos | | |

3, 9, 11, 14, 34 and 39 never come up in this build. A skin may test them; it will
never match.

Three are worth knowing about before you write a branch for them:

- **21, the USB screen, is never reached.** The firmware draws that screen
  itself and your `.sbs` is not rendered at all while the cable is in. A theme
  can give it a picture instead: see §6 of [`theme-guide.md`](theme-guide.md).
- **22, the album covers carousel, draws only your status bar** — and only
  while `Settings > Appearance > Carousel > Status Bar` is on. The rest of the screen is the
  carousel's, coloured from the `.cfg` rather than from your skin.
- **12, the option chooser, is not a setting's values.** Those, a theme
  option's and a button's actions open as a card over the screen they were
  chosen from, and `%cs` keeps that screen's number while the card is open.
  12 is the lists of Moods, Journeys, Decades and the radio's presets.

---

## Changed behaviour: the `%Q` tags take over the quickscreen

The eight quickscreen tags are `%QT`/`%Qt`, `%QR`/`%Qr`, `%QB`/`%Qb` and
`%QL`/`%Ql` — the name and the value of each of the four settings. **Naming any
one of them in a `.sbs` stands the firmware's own layout down**, and the
quickscreen becomes whatever your base skin draws on `%?if(%cs, =, 10)`.

It is the whole screen or none of it. There is no way to keep the built-in
layout and add to it, and no way to skin one of the four positions — the tags
are counted at load, so a single `%Qt` left in from a theme you started from
takes the screen and leaves it blank.

The tags report the settings and nothing else; the wheel and the four buttons
keep their usual meanings. Draw the four positions where the buttons are — top,
bottom, left, right — or the screen stops explaining itself.

---

## Changed behaviour: `%Tl` means any recent input

`%Tl(seconds)` is upstream's "touched recently" tag. With no touchscreen here it
answers for the buttons and the click wheel instead: true for `seconds` after
the last press or wheel turn, 10 if you leave the argument out. Opening the
music player restarts the count, so a screen slow to open does not arrive
idle. Use it to clear things away while the player is left alone:

```
%?Tl(10)<%Vd(Panel)|>         # show the Panel viewports until 10 s idle
```

It takes the seconds only. Upstream's touch-region form has nothing to refer to
here. The input that brings things back still does its usual job, so on the
music player a wheel turn changes the volume as it wakes the screen.

---

## Changed behaviour: `%St` with a setting this build lacks

`%St(name)` naming a setting this player does not have reads as off and draws
nothing, where upstream fails the whole skin. A theme made for upstream that
tests a tuner, recording or bookmark setting still loads, and takes its
"off" branch. CheckWPS prints `WARNING: Unknown setting` for each one, so a
misspelt name still shows up there.

Three settings are gone because the player now always does one thing, and
they read as that: `gather runtime data` and `tagcache_autocommit` are `on`,
and `tagcache_ram` is `quick`.

```
%?St(gather runtime data)<%Vd(Stats)|%Vd(NoStats)>   # always shows Stats
```

---

## Changed behaviour: `%ft` key matching

`%ft(file, key)` (read the text following `key` in a file) now **trims
whitespace around `key`** and **skips the whitespace between the key and its
value**. In practice this means:

- `%ft(prefs, mode:)` and `%ft(prefs, mode: )` behave identically — you no
  longer have to match the file's exact spacing.
- For a line `mode: artist`, either form returns `artist` (no leading space).

If you previously relied on `%ft` returning a value's leading space verbatim
(e.g. reading a line whose value is a single space), that no longer works —
compute spacing in the skin instead.

---

## Changed behaviour: `%pL` and `%pR`, a VU reading

`%pL(vu)` and `%pR(vu)` are the left and right peak levels moving like a VU
meter's needle: they rise to a new level in about 300 ms and fall back over
about 1.5 s. Plain `%pL` is the loudest peak since the screen last drew, so a
needle drawn from it jumps. The range is plain `%pL`'s, 0 to 32768 as text,
on the scale set for the peak meter.

```
%?if(%pL(vu), >, 54, 6)<%xd(Red)|>    # light when the level passes 90%
```

The fourth argument of `%if` is the scale, and it is read in tenths: `6`
scales the level to 0–60, and `600` to 0–6000. Leave it out and `%if`
compares the 0–32768 the tag shows.

The meters redraw 10 times a second, so a needle still moves in steps, but
smaller ones.

---

Consult the Rockbox skin manual for the standard tags and treat this document as
the delta on top.

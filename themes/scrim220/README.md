# Scrim 220 and Scrim 220 P

## Details

- Original theme for PodBox, after Scrim.
- Created by: Anthony Fletcher
- License: CC BY-SA 3.0 (https://creativecommons.org/licenses/by-sa/3.0/deed.en)

Scrim for the iPod photo's 220x176 screen: menus with an icon on every row,
covers beside albums and artists, a header over an album's tracks, and a
playing screen with the cover beside a strip holding the status icons, the
track number and a spectrum, between black bars across the top and foot,
and the song's title and artist in a box over both. Its colours follow the
cover that is playing. For the iPod photo only.

With `Settings > Appearance > Interface Elements > Scroll Bar` on, a list too long for the screen has a thin line
beside it with a marker in the selection's colour, as long as the share of the
list on screen. Loading Scrim 220 switches it off.

Scrim 220 P is the other playing screen: the cover centred near the top, the
title and sub-line under it, and the progress along the foot with the times
either side, over a blurred copy of the cover.

When no cover is drawn, the menus, and the playing screens where the cover
would be, show a gradient instead of black: the album's colours, falling from
a lit top to near-black, or slate when there are no colours to take.

`Playlists > Radio` has Scrim's own tuner, the same for both: the album's
colours as a dark gradient with a soft glow behind a dial on a frosted panel,
the station and its frequency above it, the title and artist below with the
progress bar, and five small bars top right showing how near a station the
needle is, or a pause sign while the station is paused.

## Fonts

- Noto Sans (`14`/`16`/`18`/`22-noto-sans*`)
  - Copyright 2022 The Noto Project Authors (https://github.com/notofonts/latin-greek-cyrillic)
  - Noto Sans built from MicroNotoSans - a fork of Noto Sans by Evan Kenny aka [Dook](https://d00k.net/)
  - Copyright 2026 Micro Noto Sans Authors (https://github.com/D0-0K/MicroNotoSans)
  - SIL Open Font License, Version 1.1 — `/.rockbox/fonts/LICENSE-Noto.txt`
- Icons (`12x12-icons`, `24x24-icons`), based on Material Design Icons
  - Created by Google (https://fonts.google.com/icons)
  - Apache License Version 2.0 — `/.rockbox/fonts/LICENSE-Material-Design-Icons.txt`

## Screenshots

<img src="ss_1.png"/>
<img src="ss_2.png"/>
<img src="ss_3.png"/>
<img src="ss_4.png"/>
<img src="ss_5.png"/>

## Installation

Scrim 220 comes in the PodBox zip for the iPod photo, and is the theme it
starts on. Switch between `scrim220` and `scrim220_p` via `Settings >
Appearance > Load Theme`.

## Preferences

Edit `/.rockbox/themes/scrim220.preferences` on the player, then load the
theme again to pick the change up.

| Preference | Values | Default | What it does |
|---|---|---|---|
| `sub-line mode` | `artist`, `album`, `artist-album`, `album-artist`, `playlist_name` | `artist` | What the line under the track title shows. Both `scrim220` and `scrim220_p`. |
| `auto-hide` | `off`, `5`, `10`, `30` | `off` | Seconds without a button press or wheel turn before the track title, sub-line, progress bar and status icons clear away. Any input brings them back. `scrim220` only. |
| `play-pause icon` | `current`, `next` | `current` | `current` shows what is happening; `next` shows what pressing Play will do -- pause while a track plays. `scrim220` only. |
| `spectrum peaks` | `on`, `off` | `on` | Falling peak caps on the spectrum analyser. `scrim220` only. |
| `episode notes` | `on`, `off` | `on` | The selected podcast episode's notes in a box below its list, which is shorter for it. Off, the lists keep all their rows. |
| `album header` | `on`, `off` | `on` | The cover, name and counts above an album's tracks, a book's chapters and a podcast's episodes, which then show fewer rows. Off, the lists keep all their rows. |

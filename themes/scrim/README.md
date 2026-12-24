# Scrim and Scrim_p

## Details
- Original theme for PodBox.
- Created by: Anthony Fletcher
- License: CC BY-SA 3.0 (https://creativecommons.org/licenses/by-sa/3.0/deed.en)

With `Settings > Appearance > Interface Elements > Scroll Bar` on, a list too long for the screen has a thin line at its
right edge with a marker in the selection's colour, as long as the share of
the list on screen. Loading Scrim switches it off.

## Without a cover

When no cover is drawn, the menus, and Now Playing in the cover's square,
show a gradient instead of black: the album's colours, falling from a lit
top to near-black, or slate when there are no colours to take.

## Radio

`Playlists > Radio` has Scrim's own tuner. It shows no cover, so a station
starts without waiting for one: the album's colours become a dark gradient
with a soft glow behind a tall dial on a frosted panel, with a mark at each
station and the needle in the album's brightest colour. The station and its
frequency sit centred above the dial, the title and artist below with Now
Playing's progress bar, and five small bars top right show how near a
station the needle is, or a pause sign while the station is paused. `scrim` and `scrim_p` share
the same tuner.

## Fonts

Scrim ships with the firmware, so its fonts land in `/.rockbox/fonts/` on the
player, each with its full licence text beside it.

- Material Design Icons (`24x24-icons`)
  - Created by Google (https://fonts.google.com/icons)
  - Apache License Version 2.0 — `LICENSE-Material-Design-Icons.txt`
- Noto Sans and Noto Serif (`12`/`18`/`22`/`26-noto-sans*`, `22-noto-serif`)
  - Copyright 2022 The Noto Project Authors (https://github.com/notofonts/latin-greek-cyrillic)
  - Noto Sans built from MicroNotoSans - a fork of Noto Sans by Evan Kenny aka [Dook](https://d00k.net/)
  - Copyright 2026 Micro Noto Sans Authors (https://github.com/D0-0K/MicroNotoSans)
  - SIL Open Font License, Version 1.1 — `LICENSE-Noto.txt`

## Screenshots

<img src="ss_2.png"/>
<img src="ss_3.png"/>
<img src="ss_1.png"/>

## Installation

Scrim is shipped with PodBox.  Switch between `scrim` and `scrim_p` via `Settings > Appearance > Load Theme`.

## Preferences

Edit `/.rockbox/themes/scrim.preferences` on the player, then load the theme
again to pick the change up.

| Preference | Values | Default | What it does |
|---|---|---|---|
| `sub-line mode` | `artist`, `album`, `artist-album`, `album-artist`, `playlist_name` | `artist` | What the line under the track title shows. Both `scrim` and `scrim_p`. |
| `auto-hide` | `off`, `5`, `10`, `30` | `off` | Seconds without a button press or wheel turn before the track title, sub-line, progress bar, times and status icons clear away. Any input brings them back. `scrim` only. |
| `play-pause icon` | `current`, `next` | `current` | `current` shows what is happening; `next` shows what pressing Play will do -- pause while a track plays. `scrim` only: `scrim_p` fades the cover and draws pause bars over it instead. |
| `spectrum peaks` | `on`, `off` | `on` | Falling peak caps on the spectrum analyser. `scrim` only. |

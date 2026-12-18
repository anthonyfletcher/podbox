# iClassic 220

## Details

- After iClassic Square: https://themes.rockbox.org/index.php?themeid=1311&target=ipod6g
- Created by: Humberto Santana
- License: CC BY-SA 3.0 (https://creativecommons.org/licenses/by-sa/3.0/deed.en)

iClassic Square for the iPod photo's 220x176 screen: a title bar with the
play state on the left and a glass battery on the right, menus beside the
cover and every other list across the whole screen, a header over an album's
tracks, a book's chapters and a podcast's episodes, and Cover Flow with a tall
reflection. The playing screen has the cover with its reflection, the song's
title and five rows of your choosing beside it, shuffle and repeat under the
battery, and a two-tone progress bar with the times either side. For the iPod
photo only.

A list too long for the screen has the iPod's scroll bar beside it: a grey
track and a shaded thumb in the selected row's colours, as long as the share
of the list on screen. Loading iClassic 220 turns on `Settings > Appearance > Interface Elements > Scroll Bar`; turn it off
there and the rows run to the edge.

With `Settings > Playback > Now Playing Screen > Select Action` set to
`Scrub`, Select turns the progress bar into the iPod's scrubber: the bare
track with a diamond that the wheel moves through the song.

`Playlists > Radio` has a glossy dial card, coloured from the album playing
(grey in Dark and Light) and reflected in the page: the station and its
frequency, an ON AIR light while it plays and OFF AIR while it is paused, and the band with a mark at each
station under a red needle. The title, artist and the track's progress show
under it once a station comes in.

Three versions come with PodBox:

- `iclassic220` - the original look.
- `iclassic220_dark` - white and grey on black.
- `iclassic220_light` - black and grey on white.

In Dark and Light the progress bar, the volume bar and the selected row take
their colour from the album playing; the preferences below choose which parts
do.

## Fonts

- Noto Sans (`14`/`16`/`18-noto-sans*`)
  - Copyright 2022 The Noto Project Authors (https://github.com/notofonts/latin-greek-cyrillic)
  - Noto Sans built from MicroNotoSans - a fork of Noto Sans by Evan Kenny aka [Dook](https://d00k.net/)
  - Copyright 2026 Micro Noto Sans Authors (https://github.com/D0-0K/MicroNotoSans)
  - SIL Open Font License, Version 1.1 — `/.rockbox/fonts/LICENSE-Noto.txt`
- Icons (`12x12-icons`, `19-iclassic-icons`, `24x24-icons`), based on Material Design Icons
  - Created by Google (https://fonts.google.com/icons)
  - Apache License Version 2.0 — `/.rockbox/fonts/LICENSE-Material-Design-Icons.txt`

## Screenshots

<img src="ss_1.png"/>
<img src="ss_2.png"/>
<img src="ss_3.png"/>

### Dark:

<img src="ss_dark_1.png"/>
<img src="ss_dark_2.png"/>
<img src="ss_dark_3.png"/>

### Light:

<img src="ss_light_1.png"/>
<img src="ss_light_2.png"/>
<img src="ss_light_3.png"/>

## Preferences

Choose them in `Settings > Appearance > Theme Options`.

All three versions have these:

| Preference | Values | Default | What it does |
|---|---|---|---|
| `album_header` | `on`, `off` | `on` | The cover, name and counts above an album's tracks, a book's chapters and a podcast's episodes. `off` gives the list all its rows. |
| `episode_notes` | `on`, `off` | `on` | The selected podcast episode's notes in a box below its list. `off` gives the list all its rows. |
| `time_in_title` | `off`, `on` | `on` | The time in place of Now Playing and of the main menu's title, on the 12- or 24-hour clock `Settings > System > Time & Date Settings > Time Format` sets. |
| `info_1` to `info_5` | see below | `artist`, `album`, `position`, `none`, `none` | The five rows under the song's title on the playing screen, top to bottom. The first is a shade stronger than the rest. |
| `tilted_cover` | `on`, `off` | `on` | The cover on the playing screen turned towards the song, as the iPod's, and larger, in place of the line above it. `off` shows it facing you, with `info_top` over it. |
| `info_top` | as the rows | `none` | The line above the cover on the playing screen, on the left. Not shown with `tilted_cover` on. |

To show the battery's charge as a number beside it, set
`Settings > Appearance > Interface Elements > Battery Display` to `Numeric`.
The title between them narrows to make room.

Each of the five rows can show:

| Value | Shows |
|---|---|
| `none` | Nothing: the row is left out and the rows below close up. |
| `artist` | The artist, or the folder above the album's if the song has none. |
| `album_artist` | The album artist, or the artist if the song has none. |
| `album` | The album, or the song's folder if it has none. |
| `composer`, `genre`, `year`, `comment` | That tag. |
| `track` | The disc and track number, as `Disc 1 · Track 3`. |
| `position` | The song's place in the playlist, as `3 of 12`. |
| `format` | The format and sample rate, as `FLAC · 44.1 kHz`. |
| `bitrate` | The bitrate, as `320 kbps`, with `VBR` when it varies. |
| `rating` | The rating, in stars. |
| `plays` | How many times the song has been played. |
| `next` | The next song's title. |

The original look keeps its title bar out of the album's colours, light or
dark as you choose, and can give the play state the album's colour:

| Preference | Values | Default | What it does |
|---|---|---|---|
| `title_bar` | `light`, `dark` | `light` | The bar along the top of the screen: light grey, as the iPod's, or dark, each with a battery drawn for it. |
| `vivid_transport_icon` | `yes`, `no` | `no` | The play, pause, fast-forward, rewind and hold icon in the title bar: the album's colour, or the bar's text colour. |

Dark and Light also choose which parts take the album's colour. `yes` gives a
part the album's colour and `no` keeps it white in Dark, black in Light.

| Preference | Values | Default | What it colours |
|---|---|---|---|
| `vivid_progress_bar` | `yes`, `no` | `yes` | The progress bar on the playing screen, and the scrubber's diamond. |
| `vivid_volume_icons` | `yes`, `no` | `yes` | The speaker icons either side of the volume bar. |
| `vivid_volume_bar` | `yes`, `no` | `yes` | The volume bar, shown in place of the progress bar while the volume changes. |
| `vivid_transport_icon` | `yes`, `no` | `no` | The play, pause, fast-forward, rewind and hold icon in the title bar. |
| `vivid_title_bar` | `yes`, `no` | `no` | The bar along the top of the screen. `no` keeps it grey. |
| `vivid_title_text` | `yes`, `no` | `no` | The title bar's text: the list's name, or Now Playing. |
| `vivid_song_text` | `yes`, `no` | `no` | The song's title, on the playing screen and in the pane beside lists. |
| `vivid_selection` | `yes`, `no` | `yes` | The bar behind the selected row. |

## Installation

iClassic 220 comes in the PodBox zip for the iPod photo, and is updated with
it. Select `Settings > Appearance > Load Theme` and then `iclassic220`,
`iclassic220_dark` or `iclassic220_light` from the list.

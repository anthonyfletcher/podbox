# iClassic Square

## Details

- Original theme: https://themes.rockbox.org/index.php?themeid=1311&target=ipod6g
- Created by: Humberto Santana
- License: CC BY-SA 3.0 (https://creativecommons.org/licenses/by-sa/3.0/deed.en)

Modified to support dynamic colours and album/artist art, and redrawn after
the iPod classic: a 20px title bar with the play state on the left and a
glass battery on the right, shuffle and repeat under the battery,
gradient selection, the cover's reflection, five
rows of your choosing and a two-tone progress bar with its own reflection on the
playing screen, menus beside the cover and every other list across the whole
screen, a header over an album's tracks, a book's chapters and a podcast's
episodes, the iPod's blue dot for what is left to hear of an episode or
chapter, and Cover Flow full screen with a tall reflection.

A list too long for the screen has the iPod's scroll bar beside it: a grey
track and a shaded thumb in the selected row's colours, as long as the share
of the list on screen. Loading iClassic Square turns on `Settings > Appearance > Interface Elements > Scroll Bar`; turn it off
there and the rows run to the edge.

With `Settings > Playback > Now Playing Screen > Select Action` set to
`Scrub`, Select turns the progress bar into the iPod's scrubber: the bare
track with a diamond that the wheel moves through the song.

`Playlists > Radio` has a glossy dial card, coloured from the album playing
(grey in Dark and Light) and reflected in the page: the station and its frequency, an ON AIR light
while it plays and OFF AIR while it is paused, and the band with a mark at each station under a red needle.
The title, artist, album and year and the track's progress show under it
once a station comes in.

Three versions come with PodBox:

- `iclassic_square` - the original look.
- `iclassic_square_dark` - white and grey on black.
- `iclassic_square_light` - black and grey on white.

In Dark and Light the progress bar, the volume bar and the selected row take
their colour from the album playing; the preferences below choose which parts
do.

## Material Design Icons
- Created by Google (https://fonts.google.com/icons)
- Licensed under the Apache License Version 2.0 (https://www.apache.org/licenses/LICENSE-2.0).
- Full text: `/.rockbox/fonts/LICENSE-Material-Design-Icons.txt`

## Noto Sans Font
- Copyright 2022 The Noto Project Authors (https://github.com/notofonts/latin-greek-cyrillic)
- This Font Software is licensed under the SIL Open Font License, Version 1.1 (https://openfontlicense.org/).
- Built from MicroNotoSans - a fork of Noto Sans by Evan Kenny aka [Dook](https://d00k.net/)
- Copyright 2026 Micro Noto Sans Authors (https://github.com/D0-0K/MicroNotoSans)
- Full text: `/.rockbox/fonts/LICENSE-Noto.txt`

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
| `menu_cover` | `full`, `framed` | `full` | The cover beside the menus. `full` fills the right half of the screen, as the iPod does; `framed` shows it smaller, with its reflection and the song playing under it. |
| `album_header` | `on`, `off` | `on` | The cover, name and counts above an album's tracks, a book's chapters and a podcast's episodes. `off` gives the list all its rows. |
| `episode_notes` | `on`, `off` | `on` | The selected podcast episode's notes in a box below its list. `off` gives the list all its rows. |
| `time_in_title` | `off`, `on` | `on` | The time in place of Now Playing and of the main menu's title, on the 12- or 24-hour clock `Settings > System > Time & Date Settings > Time Format` sets. |
| `info_1` to `info_5` | see below | `artist`, `album`, `position`, `none`, `none` | The five rows under the song's title on the playing screen, top to bottom. The first is a shade stronger than the rest. A title too long for one line wraps onto two, and the title and rows are centred beside the cover. |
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

iClassic Square comes in the PodBox zip for the iPod Classic and iPod Video,
and is updated with it. Select `Settings > Appearance > Load Theme` and then
`iclassic_square`, `iclassic_square_dark` or `iclassic_square_light` from the
list.

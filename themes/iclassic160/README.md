# iClassic 160

## Details

- After iClassic Square: https://themes.rockbox.org/index.php?themeid=1311&target=ipod6g
- Created by: Humberto Santana
- License: CC BY-SA 3.0 (https://creativecommons.org/licenses/by-sa/3.0/deed.en)

iClassic for the iPod 4G's 160x128 greyscale screen, laid out as the 4G's
own: a title bar with the play state on the left and the battery on the
right, every list across the whole screen with a chevron on the selected row
where it opens a list, covers beside albums and artists, and a header over an
album's tracks, a book's chapters and a podcast's episodes.

The playing screen has the cover on the left, the song's title and four rows
of your choosing centred beside it, shuffle and repeat under the battery, and
a two-tone progress bar with the times either side.

`Playlists > Radio` has a grey dial card: the station and its frequency,
ON AIR while it plays or OFF AIR while it is paused, and the band with a mark at each station under the
needle. The title, artist and the track's progress show under it once a
station comes in.

It draws in the screen's four greys, black on white, so nothing but the
covers is dithered. For the iPod 4G only.

A list too long for the screen has the 4G's scroll bar beside it: an outlined
box with a black thumb, as long as the share of the list on screen. Loading
iClassic 160 turns on `Settings > Appearance > Interface Elements > Scroll Bar`; turn it off there and the
rows run to the edge.

## Galmuri Font
- Copyright 2019-2025 Lee Minseo (https://github.com/quiple/galmuri)
- Licensed under the SIL Open Font License, Version 1.1 (https://openfontlicense.org/).
- Full text: `/.rockbox/fonts/LICENSE-Galmuri.txt`

## Icons
- Based on Material Design Icons, created by Google (https://fonts.google.com/icons)
- Licensed under the Apache License Version 2.0 (https://www.apache.org/licenses/LICENSE-2.0).
- Full text: `/.rockbox/fonts/LICENSE-Material-Design-Icons.txt`

## Screenshots

<img src="ss_1.png"/>
<img src="ss_2.png"/>
<img src="ss_3.png"/>
<img src="ss_4.png"/>

## Preferences

Choose them in `Settings > Appearance > Theme Options`.

| Preference | Values | Default | What it does |
|---|---|---|---|
| `album_header` | `on`, `off` | `on` | The cover, name and counts above an album's tracks, a book's chapters and a podcast's episodes. `off` gives the list all its rows. |
| `episode_notes` | `on`, `off` | `on` | The selected podcast episode's notes in a box below its list. `off` gives the list all its rows. |
| `time_in_title` | `off`, `on` | `on` | The time in place of Now Playing and of the main menu's title, on the 12- or 24-hour clock `Settings > System > Time & Date Settings > Time Format` sets. |
| `info_1` to `info_4` | see below | `artist`, `album`, `position`, `none` | The four rows under the song's title on the playing screen, top to bottom. The first is black, the rest grey. A title too long for one line wraps onto two, and the title and rows are centred beside the cover. |

To show the battery's charge as a number beside it, set
`Settings > Appearance > Interface Elements > Battery Display` to `Numeric`.
The title narrows to make room.

Each of the four rows can show:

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
| `plays` | How many times the song has been played. |
| `next` | The next song's title. |

## Installation

iClassic 160 comes in the PodBox zip for the iPod 4G, and is updated with it.
Select `Settings > Appearance > Load Theme` and then `iclassic160`.

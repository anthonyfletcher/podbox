# Installing PodBox on an iPod

PodBox runs on the iPod Classic (6th and 7th generation), the iPod Video (5th
and 5.5th generation), the iPod photo and iPod color, the iPod 4G with a
greyscale screen, and the first-generation iPod mini. Nothing else: not the
Nano, the second-generation mini, the Shuffle or the Touch. For those, use
[Rockbox](https://www.rockbox.org) itself.

Coming from Rockbox or RockPod? Read
[what changes](../../README.md#coming-from-rockbox-or-rockpod) first.

## 1. The Rockbox bootloader

A player that has never run Rockbox needs its bootloader installed once
first: follow the [Rockbox installation guide](https://www.rockbox.org/manual.shtml)
for your model. If you already run Rockbox or RockPod, skip this.

## 2. Install PodBox

Download the zip for your player from the
[latest release](https://github.com/anthonyfletcher/podbox/releases/tag/latest):

| iPod | Zip |
| --- | --- |
| Classic | `rockbox-ipod6g.zip` |
| Video | `rockbox-ipodvideo-5g.zip` |
| photo / color | `rockbox-ipodcolor.zip` |
| 4G, greyscale | `rockbox-ipod4g.zip` |
| mini, 1st generation | `rockbox-ipodmini1g.zip` |

Unzip it into the root of the iPod's disk, so that the `.rockbox` folder sits
alongside your music, and eject.

The zips include three Windows tools (see
[First run](../../README.md#first-run)). If your browser or antivirus blocks
them, the `-no-tools` zips are the same without them.

> **Optional, on the iPod Classic and iPod Video: the PodBox bootloader.**
> With it the player starts PodBox even when the hold switch is on, and
> holding Menu as it starts gives you Apple's firmware. Download
> `podbox-bootloader.zip` from the
> [Bootloader release](https://github.com/anthonyfletcher/podbox/releases/tag/Bootloader),
> unzip it on a Windows PC and follow its `README.txt`. It installs over the
> Rockbox bootloader.

To try PodBox before installing it, the
[Simulator release](https://github.com/anthonyfletcher/podbox/releases/tag/Simulator)
runs it in a window on a Windows PC.

## On the iPod 4G

The 4G runs the same PodBox, drawn for its 160x128 screen in four greys,
black on white.

- **Two themes made for it come in its zip**: Scrim 160, which it starts on,
  and iClassic 160; see [its themes](../../themes/README.md#ipod-4g-160x128-greyscale).
  Themes made for the colour iPods do not fit its screen
- **Covers are drawn in the four greys.** `Settings > Appearance > Interface
  Elements > Art Dithering` chooses how: Smooth, Pattern or Classic
- **`Settings > Appearance > Contrast`** sets how dark the screen draws
- **The screen is slow to change**, so moving things smear: this impacts
  games

## On the iPod mini

The first-generation mini runs the 4G's PodBox, drawn for its smaller
138x110 screen, in the same four greys.

- **Two themes made for it come in its zip**: Scrim 138, which it starts on,
  and iClassic 138; see [its themes](../../themes/README.md#ipod-mini-138x110-greyscale).
  Themes made for the other iPods do not fit its screen
- **There is no Arcade**: the screen is smaller than a game's
- **`Settings > Battery & Power > Brightness`** dims the backlight in 16 steps
- **Covers, Contrast and the slow screen** are as on the 4G, above

## On the iPod photo

The photo runs the same PodBox, drawn for its 220x176 screen.

- **Two themes made for it come in its zip**: Scrim 220, which it starts on,
  and iClassic 220; see [its themes](../../themes/README.md#ipod-photo-220x176).
  Themes made for the other iPods do not fit its screen
- **Games fill the screen's width.** A game is drawn for 160x120, which the
  photo's screen holds 1.375 times across, so its pixels are smoothed to
  fit. For sharp pixels in a small picture in the middle, turn off
  `Fill Screen` in the game's pause menu (hold `Menu`), under `Settings`;
  each game remembers its own

## Updating

Copy the iPod's `.rockbox` folder to your computer first, then unzip the new
release over the old one. Your settings, library database, play counts and
places in books are kept: the zip contains none of them.

## Going back

- **To Rockbox:** delete `.rockbox` and install Rockbox as its own guide
  says, or put back the copy you made before installing PodBox
- **To Apple's firmware, for one start:** slide the hold switch on as the
  iPod starts, or with the PodBox bootloader, hold `Menu`

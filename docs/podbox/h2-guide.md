# PodBox on the HiFi Walker H2

PodBox runs on the HiFi Walker H2 in place of its own firmware, from the
microSD card. The original firmware stays on the player and can still be
started.

The H2 is one of a family of players built on the same board, and the same
`rockbox-h2.zip` runs on two of its siblings: the **AIGO Eros Q** and the
**Surfans F20**. This guide covers all three; where they differ, it says so.
Not the AIGO Eros K or the AGPTek H3: PodBox has not been confirmed on
either.

You need the player, a microSD card formatted FAT32 with your music on it, a
USB-C cable and a computer.

> **Beta:** PodBox has had limited testing on these players. If something
> goes wrong, please raise an issue on the project's GitHub page.

## 1. Find your hardware revision

On the original firmware, open **System Settings > About The Player** and
read **Version**.

| HiFi Walker H2 | AIGO Eros Q | Surfans F20 | Hardware revision | Bootloader file |
| --- | --- | --- | --- | --- |
| V1.1–V1.2, V1.4–V1.6 | V1.8–V2.0 | V2.2–V2.7 | 1 or 2 | `erosqnative-hw1hw2-erosq.upt` |
| V1.3 | | | 1 or 2 | `erosqnative-hw1hw2-eros_h2.upt` |
| V1.7–V1.8 | V2.1 | V3.0–V3.3 | 3 | `erosqnative-hw3-erosq.upt` |
| V1.9–V2.4 | V2.2 | V3.4 | 4 | `erosqnative-hw4-erosq_2024.upt` |

A version newer than the table may be new hardware: stop, and ask on the
project's GitHub page first.

## 2. Install the Rockbox bootloader

The bootloader starts PodBox from the card. Download your file from
[download.rockbox.org/bootloader/aigo/native](https://download.rockbox.org/bootloader/aigo/native/),
copy it to the root of the card, and rename it `update.upt`. Put the card
in the player and run the update from the original firmware's settings.
Delete `update.upt` from the card afterwards, so the original firmware never
offers to install it again.

Do not use Rockbox Utility for these players: it installs a different build, the
one that runs on top of the original firmware, and the bootloader cannot
start it.

On some newer units the bootloader's own menu (below) is drawn mirrored. It
still works, and PodBox itself draws the right way round.

## 3. Back up the player

Before anything else, keep a copy of the player's whole flash. It holds the
original firmware, and it is also where Bluetooth's file comes from (step 5).

1. Turn the player off. Hold **Volume Up** while turning it on: the
   bootloader's menu opens.
2. Turn the wheel to **Debug tools**, under **Advanced**, press the
   centre, and choose **Dump entire flash**. It writes `flash.img` (128 MB)
   to the card.
3. Choose **Shutdown**, put the card in the computer, and keep `flash.img`
   somewhere safe.

## 4. Install PodBox

Download `rockbox-h2.zip` from the
[latest release](https://github.com/anthonyfletcher/podbox/releases/tag/latest)
and unzip it into the root of the card, so that the `.rockbox` folder sits
beside your music. Put the card back and turn the player on: PodBox starts
and builds its library.

## 5. Bluetooth

Bluetooth needs a file from your own player's firmware, which cannot be
shipped with PodBox. `h2_btfile.exe` takes it out of the backup.

With `flash.img` still at the root of the card, put the card in a Windows
computer and double-click `.rockbox\tools\h2_btfile.exe` on it. It writes
the file to `.rockbox\bluetooth\` on the card and says which it wrote: on
revision 4, `BCM4343A1_001.002.009.0122.0538.hcd`; on revisions 1 to 3,
`csr8811.psr`, which also carries your player's own Bluetooth address.
Always use your own player's backup, never someone else's.

With `flash.img` kept elsewhere, run it from a command prompt instead:
`h2_btfile flash.img E:\.rockbox\bluetooth`, with your card's drive letter.

Then turn Bluetooth on under **System > Bluetooth** and pair from
**Devices**. Without the file, Bluetooth says it failed to start, and
everything else works.

## The buttons

| Button | Press | Hold |
| --- | --- | --- |
| Centre | Select; on Now Playing, play and pause | Go to Now Playing; on Now Playing, stop |
| Menu | Options for what is highlighted | Quick Screen |
| Back | Back a level | Main menu; on Now Playing, the Hotkey |
| Previous, Next | Previous or next track | |
| Wheel | Move through a list; on Now Playing, volume | |
| Volume + and − | Volume | |
| Power | | Turn off |

## How it differs from the iPods

The [README](../../README.md) and the other guides describe PodBox on the
iPods. On the H2 it is the same PodBox, with these differences.

**Not on the H2:**

- The Arcade and its games
- Two buttons pressed together, so **Select + Play Action** does nothing;
  the Hotkey is Back held on Now Playing
- **Screen Colour** (Night, Auto Night and Black and White)
- Docks on the 30-pin connector, TV out and the earphone remote
- Screen Transitions: the setting is there, but screens change without
  sliding

**Bluetooth**, which the iPods do not have:

- Settings under **System > Bluetooth**: start-up, turning off when idle,
  and the codec tried first. LDAC and aptX sound better than SBC, and take
  more of the processor
- Its own sound, like a USB DAC's or a car's:
  **Settings > Sound > Outputs > Bluetooth Sound**, the headphones' by
  default
- When headphones or a speaker disconnect, the music moves back to the
  headphone socket, paused
- **Loudness Compensation**, and **Valve Drive** on **With Volume**, work on
  the headphone socket only, as on a dock or car
- **System > Signal Path** shows the Bluetooth device at the end of the
  line, and **System > Debug Logs > Bluetooth Log** records the radio's
  traffic for a problem report

**Sound:**

- The volume and Bass, Treble and Balance are worked out by the processor,
  so they cost a little, where an iPod's audio chip does them for nothing
- Hi-res files up to 192 kHz play at their own rate, not brought down to
  44.1 or 48 kHz. Every effect then has more samples to work on, so they
  are still the heaviest files to play
- **Output Quality** has **DAC filter roll-off** and **Output Select**
  (headphones or line out) in place of the iPods' chip settings

**USB DAC:** the H2 powers a DAC from its own battery, which the iPods
cannot. Plug the DAC in and choose **DAC** under **System > Change
Connection**, or **Turn On** under **System > Connections > USB DAC Output**.
The battery does not charge while it powers the DAC. With a charger on a USB
splitter, the DAC starts by itself as on the iPods. A headset's buttons work
through the DAC, as on the iPods. Only hardware revision 4 has been tried; on
revisions 1 to 3 the H2 may not power the DAC, and a DAC with its own supply
or a charger on a splitter is the safe way.

**Cars:** over USB a car or dock sees the player as an iPod Classic. If one
takes control but plays nothing, try another model under
**System > Connections > Car > Identify As**.

## Updating

Copy the card's `.rockbox` folder to your computer first, then unzip the new
release over the old one. Your settings, library database, play counts and
Bluetooth file are kept: the zip contains none of them.

## Going back to the original firmware

Hold the centre button while turning the player on to start the original
firmware once. Without PodBox on the card, the bootloader opens its menu at
every start instead: choose **Hiby Player** there.

# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

Behavioral guidelines to reduce common LLM coding mistakes. Merge with project-specific instructions as needed.

**Tradeoff:** These guidelines bias toward caution over speed. For trivial tasks, use judgment.

## 1. Think Before Coding

**Don't assume. Don't hide confusion. Surface tradeoffs.**

Before implementing:
- State your assumptions explicitly. If uncertain, ask.
- If multiple interpretations exist, present them - don't pick silently.
- If a simpler approach exists, say so. Push back when warranted.
- If something is unclear, stop. Name what's confusing. Ask.

## 2. Simplicity First

**Minimum code that solves the problem. Nothing speculative.**

- No features beyond what was asked.
- No abstractions for single-use code.
- No "flexibility" or "configurability" that wasn't requested.
- No error handling for impossible scenarios.
- If you write 200 lines and it could be 50, rewrite it.

Ask yourself: "Would a senior engineer say this is overcomplicated?" If yes, simplify.

## 3. Surgical Changes

**Touch only what you must. Clean up only your own mess.**

When editing existing code:
- Don't "improve" adjacent code, comments, or formatting.
- Don't refactor things that aren't broken.
- Match existing style, even if you'd do it differently.
- If you notice unrelated dead code, mention it - don't delete it.

When your changes create orphans:
- Remove imports/variables/functions that YOUR changes made unused.
- Don't remove pre-existing dead code unless asked.

The test: Every changed line should trace directly to the user's request.

## 4. Goal-Driven Execution

**Define success criteria. Loop until verified.**

Transform tasks into verifiable goals:
- "Add validation" → "Write tests for invalid inputs, then make them pass"
- "Fix the bug" → "Write a test that reproduces it, then make it pass"
- "Refactor X" → "Ensure tests pass before and after"

For multi-step tasks, state a brief plan:
```
1. [Step] → verify: [check]
2. [Step] → verify: [check]
3. [Step] → verify: [check]
```

Strong success criteria let you loop independently. Weak criteria ("make it work") require constant clarification.

## 5. Documentation

**Comments describe the destination, not the journey.** A reader needs what the
code does and why it is that way, not how you got there.

**The trap exception is about content, not form.** A trap someone would
otherwise fall into earns its comment - but state it as a present-tense rule.
These two carry the identical warning:

```c
/* Trap: writing along rows instead is ~20% slower - the per-column state
 * moves from registers into arrays. */
```
```c
/* Turning this inside out to write along rows was tried and is ~20% slower. */
```

The second is the same fact told as a war story. Only the first is allowed.
This is the rule that gets broken most, because almost any rejected alternative
can be called a trap - so the test is the wording, not the justification. If you
write *was tried*, *used to*, *previously*, *at first*, *the old code*,
*turned out* or *we tried*, you are narrating. Rewrite the sentence as a rule.

**Be brief - and check it, don't feel it:**
- A blank line inside a comment block usually means it is too long. One
  paragraph is the target; a second needs a reason.
- A comment longer than the code it explains is suspect. File headers are
  exempt; they carry the file's parts map.

The journey belongs in the commit message, if anywhere.

**A document has a reader. Write to them, not to the next implementer.**
A guide, a reference or a README is read by someone trying to *use* the
thing - a theme author, a player owner, whoever runs the script. They are not
deciding whether the design was right, and telling them it was is noise. This
is the same fault as narrating in a comment, one level up: it is writing to
the wrong reader.

Three things to cut:

- **Design defences.** *and there should not be*, *that is deliberate*, *on
  purpose*, *considered and rejected*, *would be worse*, *is the right call*.
  The reader cannot act on any of it. A recommendation is not a defence -
  "use `auto` unless you need to pin the colours" tells them what to do, and
  stays.
- **Mechanism they cannot see.** Internals earn a line only when they predict
  something the reader will hit. "one cached bitmap serves every row" earns
  its place, because it says why no filter is offered; "the row config is
  remembered once the tag renders and is never cleared" does not.
- **Source paths and line numbers**, in any document whose reader does not
  have the tree open. `settings_list.c` means nothing to someone writing a
  theme. An internals document is the exception and should say so at the top.

The test, sentence by sentence: **what does the reader do differently for
having read this?** If the answer is nothing, it belongs in the commit message
or in `.specifications/`, not in the document. Apply it hardest to the
sentence you were proudest of.

---

**These guidelines are working if:** fewer unnecessary changes in diffs, fewer rewrites due to overcomplication, and clarifying questions come before implementation rather than after mistakes.

## Project Overview

PodBox is a fork of Rockbox, the open-source replacement firmware for
digital audio players. Written in C (gnu11) with ARM assembly where performance
demands it. Licensed under GPLv2.

Upstream Rockbox supports 80+ targets across several architectures; **this fork
builds six**: five iPods (ARM) and the HiFi Walker H2 (MIPS). Three are
320x240 in colour, one 220x176 in colour, and two greyscale, at 160x128 and
138x110. The wider target trees under `firmware/target/` are still present
but are neither built nor tested here.

## Custom Build Targets

This tree is a custom build for **iPod Classic 6G/7G**, **iPod Video 5G/5.5G**, **iPod 4G** (greyscale), **iPod photo**, **iPod mini 1G** and **HiFi Walker H2**. Changes may diverge from upstream Rockbox to suit these targets. The Classic, Video and H2 share the same 320x240 screen size and most app-layer code, but have different SoCs, USB controllers, and board-level drivers:

- **iPod Classic (6G/7G):** S5L8702 SoC, DesignWare USB OTG, CS42L55 codec. Config: `ipod6g`. SSD power management, and the inline earphone remote.
- **iPod Video (5G/5.5G):** PP5022 SoC, ARC USB OTG, WM8758 codec. Config: `ipodvideo`. UI features (Cover Flow, dynamic colors, themes).
- **iPod 4G (greyscale):** PP5020 SoC, 160x128 panel with four greys. Config: `ipod4g`. The app layer draws in RGB565 (`HAVE_LCD_SHADOW_GREY`) and the LCD driver dithers each frame to the panel's greys, so skins and code see a colour screen; covers are diffused to the four greys as they are drawn (**Art Dithering**). Its codec IRAM is 48 KB, not the PP5022's 80 KB. It boots from upstream's Rockbox bootloader; the PodBox bootloader does not cover it.
- **iPod photo / iPod with colour display:** PP5020 SoC, 220x176 colour panel. Config: `ipodcolor`. The panel takes byte-swapped RGB565, so the driver swaps each line as it writes it and the app layer sees plain RGB565. 48 KB codec IRAM and upstream's bootloader, as on the 4G.
- **iPod mini (1st generation):** PP5020 SoC, 138x110 panel with four greys. Config: `ipodmini1g`. The 4G's build on a smaller screen: the same shadow-grey drawing, upstream's bootloader, and no Arcade, since its screen is smaller than a game's.
- **HiFi Walker H2:** Ingenic X1000 (MIPS), 320x240. Config: `erosqnative`, upstream's Eros Q port, which also runs the AIGO Eros Q and Surfans F20. Takes the Classic's themes. Has Bluetooth (Bluedroid, `lib/bluedroid/`), which the iPods do not; has no Arcade, no 30-pin docks or TV out, and no two-button chords. Toolchain `mipsel-elf`. Boots from upstream's bootloader.

Connectivity works on the Classic and the Video, and is built for the other
players too, where little has been tested on hardware; the H2 has no 30-pin
connector, so its accessories are USB and Bluetooth only. `.specifications/interface-matrix.md`
is the one-page state of it, and names the specification for each:

- **USB sound card** (a computer plays through the player) behind the **USB
  Sound Card** setting, off by default.
  `.specifications/COMPLETED/usb-audio.md`.
- **USB DAC output** (the player as USB host, class 1 and 2 DACs). The player
  supplies no VBUS. `.specifications/COMPLETED/usb-host-mode.md`.
- **USB iAP** through upstream's `USB_ENABLE_IAP` gate unchanged: an Onkyo
  ND-S1 dock selects configuration 2 and plays the player's audio out over
  S/PDIF. `.specifications/COMPLETED/usb-audio-source.md`.
- **Serial iAP** (`apps-ipod/iap/`): an Onkyo DS-A3 dock authenticates and its
  remote drives the player.
- **iAP2 to a car** (`firmware/usbstack/usb_iap2*.c`): a car that expects an
  iPhone (a Mazda CX-30) plays from the player, browses its library and
  playlists, and shows covers. `.specifications/carplay.md`, with the source
  of every protocol fact in `carplay-provenance.md`.

All three iAP transports sit behind **Accessory Protocol**, on by default;
iAP2 also behind its own **Support iPhone Accessories** (Off/Auto/On, Auto by
default). **Debug > USB log**, **Debug > Serial iAP** and **System > Debug
Logs > USB and Accessory Log** (both transports' frames, in `usb.log`) are the
diagnostics; keep them.

## Build Commands

Rockbox requires out-of-tree builds. Cross-compiler toolchains are built via 
`tools/rockboxdev.sh`.

**Environment note:** the cross-compiler (`arm-elf-eabi-gcc`) may not be present
on the machine this repo is checked out on. If it is missing, the build cannot
run locally -- ask rather than installing a toolchain, and do not assume `sudo`
is available.

**The application layer is `apps-ipod/`, so every configure invocation needs
`--appsdir=apps-ipod`.** `build-hw.sh` passes it; a hand-rolled configure that
omits it will silently build against whatever is in `apps/` instead.

```bash
# Simulator builds (clean) — output in build-sim-<target>[-win32]/
./build-sim.sh               # iPod Classic 6G (default), for this machine
./build-sim.sh 5g            # iPod Video 5G
./build-sim.sh 5g win        # cross-compile a 64-bit Windows .exe
./build-sim.sh 4g            # iPod 4G, greyscale
./build-sim.sh photo         # iPod photo
./build-sim.sh mini          # iPod mini 1G
./build-sim.sh h2            # HiFi Walker H2

# Hardware builds (clean) — output in build-hw-<target>/
./build-hw.sh                # iPod Classic 6G (default)
./build-hw.sh 5g             # iPod Video 5G
./build-hw.sh 4g             # iPod 4G, greyscale
./build-hw.sh photo          # iPod photo (ipodcolor)
./build-hw.sh mini           # iPod mini 1G (ipodmini1g)
./build-hw.sh h2             # HiFi Walker H2 (erosqnative)
./build-hw.sh ipod6g         # explicit target name
./build-hw.sh ipodvideo      # explicit target name

# Incremental rebuild
cd build-hw-ipodvideo && make -j"$(nproc)" && make zip && ../bundle-theme.sh && ../bundle-help.sh && ../bundle-trim.sh && ../bundle-speech.sh && ../bundle-font.sh && ../bundle-games.sh && ../bundle-video.sh && ../bundle-tools.sh

# Non-interactive configure (reference)
../tools/configure --target=ipodvideo --type=n --appsdir=apps-ipod  # 5G
../tools/configure --target=ipod6g    --type=n --appsdir=apps-ipod  # 6G
../tools/configure --target=ipod4g    --type=n --appsdir=apps-ipod  # 4G
../tools/configure --target=ipodcolor --type=n --appsdir=apps-ipod  # photo
../tools/configure --target=ipodmini1g --type=n --appsdir=apps-ipod # mini
../tools/configure --target=erosqnative --type=n --appsdir=apps-ipod # H2

# Other make targets
make codecs                 # codecs only
make bin                    # binary only
make zip                    # create deployment zip (themeless -- see below)
make reconf                 # reconfigure after tools/configure changes
make clean / make veryclean
```

**Theme bundling — `make zip` is not enough.** `tools/buildzip.pl` is kept as
close to upstream as possible and knows nothing about this fork's theme, so a
zip straight from `make zip` has **no Scrim, no first-boot `config.cfg`, no
setting explanations, no title trimming patterns, no speech
dictionary, no Arcade text font, no Arcade games and, on the iPod Video,
no video image**. Follow it with the
bundle scripts -- `../bundle-theme.sh`, `../bundle-help.sh`,
`../bundle-trim.sh`, `../bundle-speech.sh`, `../bundle-font.sh`,
`../bundle-games.sh`, `../bundle-video.sh`, and for the player
`../bundle-tools.sh`, which adds the
desktop tools as `.rockbox/tools/soundscan.exe`, `database_pb.exe` and
`artcache_pb.exe`. `./build-hw.sh` runs all eight and `./build-sim.sh` the
first six; a bare `make zip` runs none.

`bundle-theme.sh` puts each player's own themes in its zip, Scrim as the
default: Scrim and the iClassic Squares on the Classic, Video and H2, Scrim
160 and iClassic 160 on the 4G, Scrim 220 and iClassic 220 on the photo, and
Scrim 138 and iClassic 138 on the mini. A theme drawn for the other screen size must not
ship, and `release.sh` refuses a zip that carries one. There is no separate
themes download.

**Scrim's `fonts/24x24-icons.fnt` is shared by path.** Every theme that ships
a file of that name overwrites the player's copy, so each must carry Scrim's,
or installing it takes Scrim's newer icons away. In this tree
`bundle-theme.sh` copies Scrim last so its copy wins. Jive and Obsede' 2 in
[podbox-themes](https://github.com/anthonyfletcher/podbox-themes) ship it
too: a change to Scrim's icon font is finished only when the same file is
copied over theirs and pushed there, which republishes that repository's
zips.

`bundle-help.sh`, `bundle-trim.sh`, `bundle-speech.sh`, `bundle-font.sh`,
`bundle-games.sh` and `bundle-video.sh` are the six whose absence is silent.
The first ships `docs/podbox/settings-help.txt` as
`.rockbox/docs/settings-help.txt`, and without it every **Explain** entry in a
setting's context menu finds no file and shows nothing. The second ships
`apps-ipod/trim.config` as `.rockbox/trim.config`, which is the whole of what
**Trim Titles** trims -- there is no compiled-in copy, so without it the
setting switches on and does nothing. The third ships the synthesiser's
`.rockbox/speech/cmudict.bin` (written from the CMU dictionary, fetched into
`~/.cache/podbox-speech` the first time) and the build's own
`.rockbox/langs/english.vstrings`; without them the Built-in voice says
nothing. The fourth ships `.rockbox/games/font.bin`, the Arcade's
`FONT.WORLD` kana, Hangul and ideographs (written by
`arcade/sdk/gen_textfont.py` from Fusion Pixel, fetched into
`~/.cache/podbox-font` the first time); without it a cart's Japanese,
Chinese and Korean text shows as `?`. The fifth builds each cart in
`arcade/games/` into `.rockbox/games/<folder>.pbg` with the SDK's compiler,
which needs Node (on the build server, `~/.local/node`) and installs the
SDK's npm packages the first time; without it the main menu's Arcade has no
games. The sixth ships the iPod Video's VideoCore images from
`firmware/target/arm/ipod/video/bcmfw/` to `.rockbox/`, and adds nothing on
another player: without `bcmvideo.bin` no video plays on the 5G, and without
`bcmcfb.bin` the carousel is drawn by the ARM instead of the BCM2722. None
makes anything else misbehave, so a zip built by hand without them looks
finished.

`bundle-theme.sh` also deletes the `classic_statusbar` theme, which
`buildzip.pl` copies straight out of `wps/` without consulting `WPSLIST`. It
removes the directory *and* the two loose `classic_statusbar.{sbs,rsbs}` files
written beside it -- a `wps/classic_statusbar/*` pattern does not match those.

**Configure build types:** (N)ormal, (B)ootloader, (C)heckWPS, (D)atabase and
(S)imulator all work. (W)arble is offered by `tools/configure` and does not.

**The simulator builds and runs** -- SDL2 and a host compiler, output
`rockboxui`, storage in `simdisk/` beside it. A Windows `.exe` cross-compiles
with `--type=as6` (that is **(A)dvanced** plus `s` and `6`; plain `--type=s6`
silently gives a *normal* build). Follow either with `make zip` and
`bundle-theme.sh`, `bundle-help.sh`, `bundle-trim.sh`, `bundle-speech.sh`,
`bundle-font.sh` and `bundle-games.sh`, then unzip into `simdisk/`, or it
starts themeless.
Read `apps-ipod/sim/README.md` before touching any of it.

```bash
mkdir /tmp/cwps && cd /tmp/cwps
<root>/tools/configure --target=ipodvideo --type=c --appsdir=apps-ipod && make
```
Three fork-specific notes, since the tools' own READMEs are upstream's and say
nothing about any of them:

- **CheckWPS must run from the theme's root folder**, the one holding
  `.rockbox`: `checkwps .rockbox/wps/<name>.sbs .rockbox/wps/<name>.wps`, or
  `checkwps .rockbox/themes/<name>.cfg`. From inside `.rockbox` it fails on
  the fonts rather than the skin, and a `%ft` file is not found: the tag is
  dropped and the skin still passes. A skin named bare
  (`wps: scrim`) is not really checked: it finds the bitmap folder of that
  name and passes.
- **It links this fork's skin engine, not upstream's**, so it accepts every tag
  the player does. `tools/checkwps/SOURCES`, `checkwps.make` and
  `tools/checkwps/include/` are all fork files now; `tools/checkwps/stubs.c`
  stands in for the rest of the firmware and says which caller relies on each
  answer. A new setting whose callback is not in there fails the link.
- **A failure after the parse prints no line and no caret** -- a missing font or
  bitmap is a `debugf`, which only `-v` shows. On a case-sensitive filesystem
  that is usually a filename's capitalisation, which FAT on the player does not
  care about.

The `--type=c` build needs no SDL, and `configure` checks for SDL only for the
builds that use it, so CheckWPS and warble skip the check.

The (D)atabase build is upstream's tool and writes upstream's database, which
this firmware does not read. The one that ships is `tools/database_pb/`: it
compiles `apps-ipod/database/tagcache.c` with `-DDBTOOL` against a Windows
simulator build, like soundscan, and runs one Update (or `--rebuild`) against
a mounted player. `tagcache_tool_run()` is its whole entry point, so a change
to the database thread's Update or Rebuild sequence belongs there too.
`tools/artcache_pb/` is built the same way around `art_cache.c`: it opens the
database with `tagcache_tool_open()` and runs one pass through
`art_cache_tool_run()`, which records the marks the background task would. A
simulator-built database proves nothing about either tool: the simulator
stores paths without `/<HDD0>` and file times as true UTC, where the player
does neither -- test against a copy of a player's `.rockbox/library`.

**Sanitizers:** `--with-address-sanitizer` and `--with-ubsan` flags to configure.

**Default CFLAGS:** `-W -Wall -Wextra -Wundef -Os -nostdlib -ffreestanding -Wstrict-prototypes -pipe -std=gnu11`

## Architecture

### Layer Structure

```
bootloader/    — Minimal boot code, loads main firmware
firmware/      — HAL, kernel, drivers, filesystem, low-level services
lib/           — Shared libraries (rbcodec, skin_parser, fixedpoint, tlsf)
apps-ipod/      — Application layer: UI, playback engine, codecs loader, i18n
```

The application layer is `apps-ipod/`, not `apps/`. `tools/configure --appsdir`
selects it and `build-hw.sh` passes it; see the `COREAPPSDIR`/`APPSBUILDDIR`
variables in `tools/root.make`.

`apps-ipod/` is grouped into domain subdirectories rather than upstream's flat
directory. **Read `apps-ipod/README.md` before adding or moving a file there** -- it
documents the layout and what belongs in each directory.

### Target Tree

Hardware abstraction is organized hierarchically under `firmware/target/`:
```
firmware/target/<cpu_arch>/<soc>/<manufacturer>/<model>/
```
Each target has a config header at `firmware/export/config/<modelname>.h` defining all hardware capabilities via `#define` macros. The central `firmware/export/config.h` includes an auto-generated `autoconf.h` (from configure) that selects the correct target header.

### SOURCES Files (Build System)

Source file selection uses `SOURCES` files (not per-target Makefiles). These are preprocessed with the C preprocessor, using `#ifdef` conditionals based on target config defines. This is how a single build system handles all 80+ targets. Key SOURCES files: `firmware/SOURCES`, `apps-ipod/SOURCES`.

### Plugins: removed

There is no plugin system. Upstream's dynamically loaded `.rock` files, the
`plugin.h` API struct and `plugin_start()` are all gone; `ROCKS` is empty and
`make rocks` builds nothing. What were plugins are now either core screens
(text and image viewers, properties, playing time) or deleted outright. Do not
add one -- put the code in the core.

**Watch for stubs left behind by the removal.** A plugin-backed feature could
survive as an entry point that compiles, is reachable from a menu and does
nothing. The pitch screen was the last of these and is now gone entirely --
screen, keymap context, `ACTION_PS_*` codes, activity and settings. Nothing in
`apps-ipod/` can change pitch or speed any more, so **do not go looking for a
pitch UI**: `HAVE_PITCHCONTROL` is still defined because it gates real DSP code
in `lib/rbcodec`, and `global_status.resume_pitch`/`resume_speed` still exist
because `firmware/sound.c` and `lib/rbcodec/dsp/tdspeed.c` write to them. The
`%Sp`/`%Ss` skin tokens keep their renderers for the same class of reason --
the tags are defined in `lib/skin_parser`, so dropping the renderer would leave
a tag that parses cleanly and draws nothing.

`apps-ipod/plugins/` still exists but holds only support files. Live ones:
`plugin.lds` (the codec link, via `lib/rbcodec/codecs/codecs.make`),
`credits.pl` (`apps.make`), `bitmaps/` and `plugins.make` (`tools/root.make`).
`viewers.config`, `rockbox-fonts.config` and `CATEGORIES` are vestigial --
`tools/buildzip.pl` reads its copies from a hardcoded `apps/plugins/`, never
from here.

### Codec System

Audio codecs live in `lib/rbcodec/` and are loaded as `.codec` files with their own API struct (`codecs.h`). The codec framework includes DSP processing (EQ, crossfeed, replaygain). Supports MP3, FLAC, Vorbis, Opus, AAC, ALAC, WavPack, APE, WMA, and many more.

### Memory Management

- **buflib** — Rockbox's custom compacting, handle-based allocator (`firmware/buflib*`). Two backends: `buflib_mempool` (bare-metal) and `buflib_malloc` (hosted platforms).
- **core_alloc** — Core allocation interface built on buflib.
- **TLSF** — Used for hosted/application builds (`lib/tlsf/`).

### Platform Types

The **firmware** is bare-metal native only (`PLATFORM_NATIVE`). The
**simulator** is `PLATFORM_HOSTED|PLATFORM_SDL` and does build.

`apps-ipod/` still carries almost no `SIMULATOR` conditionals: the sim is made
to fit it, not the other way round, by a shim directory (`apps-ipod/sim/`) that
supplies the symbols a hosted build lacks. The exceptions -- places where the
code itself would not compile, mostly ARM inline assembly whose `CPU_ARM` guard
had been flattened -- are tabulated in `apps-ipod/sim/README.md`. **Read that
file before adding a `#ifdef SIMULATOR` anywhere**; the rule is that a shim
must fail the way the caller already handles, and a guard is the escalation.

**The repository mirrors upstream; `apps-ipod/` is ours, and outside it the
fork changes what its features need: mostly the USB stack (`firmware/usbstack/`,
`firmware/usb.c` and the players' USB controller drivers), drivers and
firmware core for the six targets, `lib/skin_parser` and `lib/rbcodec/metadata`,
and its own tools under `tools/`; `docs/podbox/upstream-divergence.md` lists
every file. Ask before changing anything outside `apps-ipod/`.**

**Outside `apps-ipod/`, put a feature in a file of its own and call it from
upstream's code, rather than writing it into upstream's functions.** A new
file never conflicts in a merge; every edited line of an upstream file can.
Keep the hook small, and move existing fork code out when you are already
working in it, not as a refactor of its own. `manual/`,
`android/`, `backdrops/`, `screenshots/` and the stock `wps/` themes are all
still present and all unbuilt. They are
kept deliberately so `git merge rockbox/master` applies without delete/modify
conflicts. Do not prune them to tidy the tree -- being unused is not a reason
to remove something here.

**At every upstream merge, run `sh tools/upstream-apps-port.sh` before
building.** A merge lands upstream's `apps/` changes where nothing compiles
them, so each must be ported to `apps-ipod/` by hand. The script lists the
upstream commits that touch a file `apps-ipod/` has, mapped through the `was:`
markers, and marks `!!` the ones whose `firmware/` or `lib/` half merges in
and builds -- a fix that looks landed while its `apps/` half is missing. Its
default range is exactly what the next merge brings in; after a merge, pass
`--since` the old merge base and `--to` the merged commit.

`uisimulator/` is upstream-identical as well, but it is **built** -- the
simulator uses it, along with `firmware/target/hosted/sdl/`. Three files there
carry the `--screenshot` argument; `upstream-divergence.md` lists them under
*The simulator*.

### Threading

Native assembler threads (ARM, and MIPS on the H2) with cooperative
multitasking.

### The main stack and IRAM

**Treat the main (UI) thread's stack as a budget.** It is 10 KB on the 5G,
4G, photo and mini and 12 KB on the 6G and H2, in IRAM
(`firmware/target/arm/pp/app-pp.lds`, `firmware/target/arm/s5l8702/app.lds`,
`X1000_STACKSIZE` in `firmware/export/x1000.h`). A tick task panics *Main stack
overflow* once its bottom 256 bytes are touched. The deepest routes measured
on 5G frames are about 7.4 KB: a theme loaded from **Load Theme**, which
re-renders the old status bar mid-parse, and **Files** with art rows.

What spends it, none of which a build reports:

- **A local buffer on a UI path.** `char path[MAX_PATH]` is 260 bytes. Keep
  anything over about 256 bytes off the stack: `static` where the code runs
  only on the UI thread and is not re-entered while the buffer is live
  (`settings_load_config()` is re-entered, by an output change), otherwise
  buflib.
- **Inlining.** A static helper folded into its caller brings its locals;
  giving it a second caller, or shrinking it, moves frames without anyone
  touching them.
- **Depth.** Each menu level is a 472-byte `do_menu()`, and each nested
  conditional in a skin is another `skin_render_line()`, 160 bytes.

Measure rather than estimate: **Debug > Threads** shows `main`'s high-water
mark on the player. For frame sizes, add `-fstack-usage` to `GCCOPTS` in a
scratch build's `Makefile`; for whole routes, the instrumented simulator in
the git-ignored `.build/stack/`, whose `README.md` has the recipe.

**Core IRAM is 48 KB on the five iPods, and the stack sits at its top.**
With the sleep at 32 kHz's `sleep32_iram` in it, 2480 B is spare on the 5G,
3184 B on the 4G, 2608 B on the photo, 2376 B on the mini and 2864 B on the
6G, read
from `arm-elf-eabi-objdump -h rockbox.elf` as the gap between `.stack`'s
end and 0x4000c000 (0xc000 on the 6G). Every `ICODE_ATTR` or `IBSS_ATTR`
comes out of that, and past it the link fails. Make room by moving something
seldom used to SDRAM, as the voice thread's stack and TV out are, not by
shrinking the main stack. The H2's IRAM is 16 KB, and its 12 KB stack
and the IRQ stack share it with `.iram`.

**A change to `app-pp.lds` needs `ram.link` deleted** in an existing build
directory: it depends on `ipod/app.lds`, which includes it, so an incremental
build links with the old layout.

## Adding, Removing or Renaming a Setting

A setting lives in five places. Change one and the other four go stale
silently -- nothing in the build checks any of this, and the failures are all
invisible: **Explain** shows nothing, Search cannot find the row, and the guide
describes a player that no longer exists.

Touch all five, in this order:

1. `apps-ipod/settings/settings_list.c` -- the setting itself, and its cfg name.
2. `apps-ipod/lang/english.lang` -- the name shown on screen.
3. `apps-ipod/settings/settings_tags.c` -- the topic it is about, and whether
   it is advanced. **Untagged means half-findable**: Search still matches
   its name, but never its topic, and the completeness check below goes
   blind to it.
4. `docs/podbox/settings-help.txt` -- the **Explain** text, keyed by cfg name.
5. `docs/podbox/settings-guide.md` -- one table row, in the section for the
   screen the setting sits on, in menu order.

A setting with no menu entry at all -- remembered state such as the quickscreen
slots, the root menu order or the start directory -- takes step 1 only. Search
skips anything with no name to show, so the other four have nothing to say.

An **action** row (`MENUITEM_FUNCTION`) has no cfg name, so it is keyed in
`settings-help.txt` by its own on-screen label under an `action: ` namespace.
Renaming the row orphans the stanza. Dynamic-text rows are excluded on purpose
and take no stanza.

`settings-guide.md` is written from `settings-help.txt`: the same text, with
the paragraphs joined into one table cell. Where the two disagree the file is
right and the guide is stale -- edit the guide, not the file. The guide's own
**Library -- Maintenance** table is the exception; it summarises the action
rows in its own shorter words.

### Checking it

```sh
sh tools/check-settings-docs.sh    # from the repository root
```

Silence means the documents agree with the settings; every line it prints names
a setting that has fallen out of step and the file it is missing from. It runs
seven checks, and check 2 is the one that earns its keep: check 1 asks
`settings_tags.c` what the settings are, so an untagged setting is absent from
both sides of that comparison and passes it without ever having been looked at.
That is how **Audiobook Art Rows** and **Segregate Audiobooks** shipped with no
explanation.

Check 2 reads `settings_list.c` with a regexp and so has a tail of known false
positives -- the remembered-state settings and three lang description strings.
They are filtered by a `KNOWN_UNDOCUMENTED` list in the script; a genuinely
undocumented new setting goes in the documents, not in that list.

Check 5 covers the action rows, which the other four cannot see: a stanza keyed
`action: ` is checked against the phrases in `english.lang`, so renaming a row
is caught rather than silently orphaning its explanation.

Check 4 requires each guide cell to equal its own stanza, flattened; check 7
rejects a stanza heading used twice, since **Explain** shows only the first.

**What no check sees.** A setting reached through an action row has *two*
stanzas -- one under its cfg name, one under `action: ` -- and only the second
is ever shown. `settings-guide.md` quotes the first. Change one and the other
does not follow.

### Writing the text

Write for someone who has just found the setting and does not know what it
does. Say what it changes, and where it is useful or costly. Two or three
sentences: the screen is 320 pixels wide, and the reader truncates a line past
160 characters. Wrap at the file's usual width -- lines within a paragraph are
joined when read. **Explain** shows no more than 1023 bytes of a stanza and
cuts the rest without a sign; check 6 flags one that would not fit.

`bundle-help.sh` ships the file as `/.rockbox/docs/settings-help.txt`. A bare
`make zip` does not run it, and nothing else misbehaves without it, so a
hand-built zip with every **Explain** entry silently empty looks finished.

## Changing the Arcade API

`arcade/` holds the Arcade's side beside the firmware: `arcade/games/`, the
carts the firmware ships (Spike, Music Quiz and Brick Mania, one folder
each); `arcade/sdk/`, the compiler, runners, IDE and tests; and
`arcade/manual/`, the manual and its skill. The engine itself is firmware,
in `apps-ipod/games/arcade/`.

The Arcade -- the game engine in `apps-ipod/games/arcade/` and its SDK in
`arcade/sdk/` -- runs one engine in four places: the player, `pbgvm`, the
WebAssembly build behind `pbgrun` and the IDE, and the ARM rig. A change to
what a cart can call, or to what a call does, is finished only when every
one of these agrees. Most of them fail silently when stale: the IDE shows
the old hints, the manual teaches the old call, a host runner draws what the
player no longer does.

For any new, removed or changed function, argument, pool field or constant,
in this order:

1. **The engine.** The native in its file; `arcade_api.def` (argument counts;
   a new native also takes `natives_impl.h`); `vm.h` for anything shared.
   A change to `struct arcade_host` or one of its tables (`arcade_tracks`,
   `arcade_store`, ...) also takes `shell*.c`, `arcade/sdk/host/pbgvm.c` and
   `fakemusic.c`, `arcade/sdk/wasm/web.c` and `arcade/sdk/src/runner.js`.
2. **`arcade/sdk/api.md`**, one entry. The IDE's hints are built from it, and
   `test/reference.test.js` fails when its signatures disagree with
   `arcade_api.def`. `README.md` too, if `cart.json`, a tool or an option
   changes.
3. **Tests** in `arcade/sdk/test/` for the new behaviour, then `sh
   host/build.sh` and `node --test test/*.test.js`.
4. **Builds**: the WebAssembly (`wasm/build.sh`, on the build server; the wasm
   tests refuse a module older than the engine), and every player with the
   Arcade (all but the mini and the H2). A new
   engine `.c` file also goes in `host/build.sh`, `wasm/build.sh` and the
   rig's `.build/arcade-rig/build.sh`.
5. **The IDE**: rebuild `ide/dist/` (`node ide/build.js`, see the README), so
   it carries the new hints and the new engine; and anything the IDE does in
   the player's place (`ide/main.js`, `ide/game.js`) for a host change.
6. **The manual** in `arcade/manual/`: the reference page, with any
   example run and its picture and cost measured rather than guessed; its
   skill in `skill/SKILL.md`. A picture from `pbgvm --shot` is stored
   uncompressed, about 230 KB: save it as an indexed PNG.
   `test/manual.test.js` checks the links and the pictures' size.
7. **`.specifications/COMPLETED/game-engine.md`**, the design, and any cart in
   `.build/arcade_source/` that uses what changed.

## Code Style

- **C only** (gnu11). Assembly only when necessary for performance.
- **4-space indentation**, no tabs. 80-column line limit. Unix LF line endings. UTF-8.
- **Naming:** all lowercase for variables, functions, structs, enums. UPPER_CASE for preprocessor symbols and enum constants. No mixed case. No typedefs for structs.
- **Comments:** `/* C-style only */`. Use `#if 0` to comment out blocks. No `//` comments.
- **Function braces** on a new line. Otherwise follow existing file style.
- When editing existing code, follow the style already present in that file.

## Crediting Other Work

The README's **Credits and licence** credits projects, never people.
Authorship lives in git: a contributor's commit, or `Co-authored-by:`.

- **Built on the work of** is the projects PodBox started from: Rockbox
  and RockPod. A fork that builds on PodBox, or a project a feature is
  ported from, goes below.
- **Anything that ships in a build**: font, theme, library, data file,
  code in the tree. It gets an entry in the section for its area: name,
  copyright holder, licence, and a link to the full licence text. That text
  ships beside the thing, or is in `docs/LICENSES` for code in the tree.
  This is a licence obligation: a missing entry is a bug.
- **Code or a design taken from another project or fork**: one entry
  under **Other improvements**, with its link, its licence and one line on
  what was taken. Keep the copyright notices in the files copied. Check
  this against the commits' `From <project> (url)` lines.
- **Facts or ideas with no code**: credited only where a sources file
  records which came from where (`iap-sources.md`, `iap2-sources.md`).
  Otherwise the commit message.
- **People appear only where a licence names a copyright holder.**
  `docs/CREDITS` is upstream's list: add a name only when it arrives with
  code taken from Rockbox's Gerrit.

## Key Tools

- `tools/configure` — build configuration (~4900-line shell script)
- `tools/rockboxdev.sh` — cross-compiler toolchain builder
- `tools/genlang` — language file processor
- `tools/bmp2rb` — bitmap converter for Rockbox
- `tools/convbdf` — BDF font converter
- `tools/scramble` / `tools/descramble` — firmware file format tools
- `tools/buildzip.pl` — creates deployment ZIP. Kept as close to upstream as
  possible: its three local changes are the application layer's source and
  build paths and upstream's `.map` block left out, all listed in
  `upstream-divergence.md`. Fork packaging goes in the `bundle-*.sh` scripts
  instead
- `tools/convfnt` — this fork's 4bpp icon-font tool. Theme icon fonts are 4bpp
  and `convbdf`/BDF cannot round-trip them, so use this instead
- `tools/fetch/` — desktop tools that fill a library from the web:
  `art_fetch.py` (artwork for artists and albums, and through
  `art_books.py` for audiobooks, podcasts and ebooks, and `art_people.py`
  for split, track and featured artists), `lyric_fetch.py`
  (LRCLIB lyrics), `notes_fetch.py` (notes pages from MusicBrainz and
  Wikipedia), on `fetchlib.py`, whose name keys, spoken-word genres, media
  types, ebook extensions and credit parsing copy `art_name.c`,
  `db_spoken_names.c`, `lib/rbcodec/metadata/media_kind.c`, `book_index.c` and
  `db_featured_parse.c`: change those and change it. `fetch_pb.py` runs the three as
  subcommands and is the one executable that ships. Built for
  Windows and macOS by `.github/workflows/fetch-tools.yml` as the `Tools`
  release, which `release.sh` starts
- `tools/check-settings-docs.sh` — whether `settings-help.txt` and
  `settings-guide.md` still describe the settings that exist. See **Adding,
  Removing or Renaming a Setting** above
- `tools/voice.pl` — voice file generator (TTS). Paths point at `apps-ipod/`.
  `build-voices.sh <build dir>` runs `make voice` there with Piper
  (piper-tts with pyopenjtalk, in the `~/piper` venv on the build server)
  for English and the eleven translations, into `voices.zip`; `release.sh`
  publishes one per player as the `Voices` release (`--no-voices` skips it).
  A `.voice` file is numbered by that build's language strings, so any
  `english.lang` change leaves the old one rejected, and a translation that
  lacks strings speaks them in English: bring the eleven `.lang` files up to
  date before a release
- `tools/speech/` — the speech synthesiser's host side: `gen_lexicon.py`
  (`cmudict.bin`), `gen_phonemes.py` (`synth_phonemes.c` from NV Speech
  Player's `data.py`) and `text_render.c`, which renders text to a WAV on
  the build server. The synthesiser itself is `apps-ipod/speech/`, and
  `.specifications/COMPLETED/on-device-speech.md` is its specification
- `tools/theme-ide/` — the Theme IDE: a theme's files in an editor beside the
  iPod Video simulator built as WebAssembly (`tools/configure --emscripten`).
  `build.sh` builds the page and the player on the build server;
  `python serve.py <theme folder>` (or `ThemeIDE.cmd`) edits that folder in
  place, and `ctl.py` drives a running one from a script. Its tag arguments
  and screen count are read from `lib/skin_parser/tag_table.c`,
  `apps-ipod/skin/custom_tags.c` and `activity.h` at each page build; the tag
  *descriptions* and the `.options` parser (`parseOptions()`, a copy of
  `apps-ipod/skin/theme_options.c`) are `skin-core.js`'s own, so change those
  with the firmware. `apps-ipod/sim/README.md` describes the player's side.
  Theme Lens, its predecessor, is still in the git-ignored `.build/theme-lens/`.

## Debugging a Skin

**Load the `skin-debugging` skill before reading the skin engine.** It is the
resolution model -- what decides a viewport's colours, font and rectangle, and
the cross-file coupling that a skin file itself does not show -- with the tag
reference, one entry per tag, beside it. It lives in the git-ignored
`.claude/skills/`, so a fresh clone does not have it.

Most skin questions are "what did the parser decide", and three tools answer
that without reading C. Cheapest first:

```sh
.build/skinlint.exe theme.sbs             # syntax only, instant, git-ignored
checkwps --viewports theme.sbs theme.wps  # the resolved viewport table
```

`--viewports` prints each viewport's rectangle, font and colours, and marks
every colour `set`, `sbs` or `cfg` -- named on that viewport's own line,
inherited from the `.sbs` `%Vi`, or neither. **Name the `.sbs` first**: the
`.wps` then resolves against it the way it does on the player, which is the
only way that inheritance is visible at all. It ends with a count, and a `.wps`
reporting most of its viewports as `sbs` is a theme living off the browser
list's colours. The Theme IDE (above) is the third tool, for looking at the result
rather than the decisions.

**Build CheckWPS on the build server**, in a scratch directory rather than the
tree:

```sh
mkdir ~/cwps && cd ~/cwps
~/podbox/tools/configure --target=ipodvideo --type=c --appsdir=apps-ipod && make -j"$(nproc)"
```

It does not build on a Windows host, and the reason is worth knowing because it
is not specific to this tool: `tools/functions.make:24` delimits a `sed`
expression with `:`, so a `C:` drive letter splits it and `preprocess` returns
an **empty source list** -- make then links a binary with no objects rather than
reporting anything. Forcing Git-Bash-style paths past that reaches POSIX calls
in `firmware/target/hosted/filesystem-app.c` (`os_lstat`, `S_ISLNK`,
`localtime_r`) that MinGW does not have.

## Release Workflow

**There are no version tags.** Every release is the same rolling one, `latest`,
whose tag moves to the commit that was built. The release page always shows the
current build and nothing else.

**Use `./release.sh`.** It does the whole cycle from a clean tree:

```bash
export PODBOX_BUILD_SERVER=user@host   # or pass --server; never committed
./release.sh --dry-run                 # rehearse: builds + verifies, publishes nothing
./release.sh                           # for real
```

It builds all six targets on the build server from a `git archive` of HEAD,
checks each zip really contains its own themes, none of the other screen's,
and the binary, and only then replaces the
releases -- so a failed build leaves the previous ones standing. Four releases
go out: `Simulator`, `Voices`, `Bootloader` and then `latest`, each
uploaded first as a `<name>-next` draft and swapped in once all four are up;
`--draft` stops after the uploads. `Voices` is `build-voices.sh`'s zip, one
per player. `Bootloader` is
`build-bootloader.sh`'s zip: the Classic's and the Video's bootloaders (the
other four use upstream's), `ipodpatcher.exe` and
`mks5lboot.exe` built from `utils/`, and the scripts and README in
`tools/bootloader-installer/`. Then it starts
`.github/workflows/fetch-tools.yml` on the new `latest` tag, which builds the
fetch tools on Windows and macOS runners and replaces `Tools` itself
(`--no-tools` skips it). **`latest` is the only release
marked Latest** -- the other three pass `--latest=false` -- and GitHub features
that one on the repository's front page.
Release notes list every commit since the last release, using the `latest` tag
itself as the start point -- read from origin, since nothing is tagged locally
(a rolling tag in the dev checkout only goes stale). That tag always names a
commit this script published, which is why no `--since` escape hatch is needed
any more. A run refuses to publish when origin's `latest` tag is missing or not
an ancestor of HEAD (`--first-release` overrides the missing case), and caps
the list at 300 commits.

**Upgrade notes.** A change an owner should know about before updating -- a
default that moves, a library file rebuilt or read again, a setting renamed --
goes in `docs/podbox/upgrade-notes.md` as one bullet, written to the owner, in
the same commit as the change. `release.sh` prints the file under **Before you
update**, above the commit list, whenever it holds any text. Once a release
has gone out, empty the file (keep it, with nothing in it) in a commit of its
own, so the next release starts clean.

Four things about publishing that are easy to get wrong by hand, all handled
inside the script:

- **`gh`'s `file#text` sets a display LABEL, not the asset filename.** Every
  target builds a file called `rockbox.zip`, so uploading them as
  `build-hw-ipod6g/rockbox.zip#rockbox-ipod6g.zip` sends two assets both named
  `rockbox.zip`; the second collides and `gh` then deletes the release it just
  made, leaving a pushed tag and no release. Copy the zips to their published
  names *before* upload instead.
- **`gh` runs on the build server, so it needs `--repo`.** It infers the repo
  from the origin of the checkout it runs in, and the server's origin is
  upstream Rockbox, not this fork. Run from *this* machine, origin is the fork
  and `--repo` is unnecessary -- which is why the flag looks droppable and is
  not.
- **Delete the old tag before creating the release.** `gh release create` reuses
  an existing tag rather than moving it, so a leftover `latest` would publish the
  new zips against an old commit. `gh release delete --cleanup-tag` handles the
  normal case; a `git push --delete` covers a tag orphaned by a failed run.
- **Commit with explicit paths, never `git add`** -- work is often left staged
  deliberately and a bare commit sweeps it in. `release.sh` does not commit; it
  refuses to run unless the tree is already clean.

**The Arcade's repositories.** After the firmware is published, `release.sh`
runs `release-arcade.sh` (`--no-arcade` skips it; `--dry-run` rehearses it
too): from the released commit it makes the build action
(`arcade/builder` -> `podbox-arcade-builder`, its `latest` tag moved to the
release), the game template (`arcade/template` and the Arcade skill ->
`podbox-game`) and the IDE (this repository's `gh-pages`, as `ide/`), and
pushes them from this computer. Those repositories are outputs: change
`arcade/builder` and `arcade/template`, never them. The WebAssembly engine
and the text font come from the release's tree on the build server.
The same publish puts the Theme IDE on `gh-pages` as `theme-ide/`, built
there by `tools/theme-ide/build.sh`, and the web API's reference as `api/`,
from `docs/podbox/web-api.html` and `web-api.yaml`. Each publish replaces the
whole branch,
so a page meant for `gh-pages` goes in through this script or is deleted
by the next release.

Releases belong to this fork. Upstream remotes are not writable from here.

That workflow invokes `rockboxdev.sh` as `bash ./tools/rockboxdev.sh`, not
`./tools/rockboxdev.sh`. The script says `#!/bin/sh` but uses `BASH_SOURCE` to
locate its own `toolchain-patches/`, so under a `sh` that isn't bash it looks in
the wrong directory and quietly builds an *unpatched* gcc.
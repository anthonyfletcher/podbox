# Upstream commit ledger

What PodBox did about each upstream commit: adopted, declined, or not
applicable. [`upstream-divergence.md`](upstream-divergence.md) answers the
by-file question instead: which files differ from upstream, and why.

## Baselines

| Tree | Baseline | Parent |
| --- | --- | --- |
| `apps-ipod/` | **`dd21a1d1d9`**, 2026-02-10 | [RockPod](https://github.com/nuxcodes/rockpod.git), which was already ~5 months behind Rockbox. Merges from Rockbox never update this tree, and RockPod's later fixes are tracked in their own table below. |
| Everything else | **`fca9fbb4c5`**, merged 2026-12-29 | Rockbox. Everything at or before it is **Inherited**. Moves with each merge. |

## Status

| Status | Meaning |
| --- | --- |
| **Adopted** | In PodBox, often restyled, or ported as upstream's *net* state rather than commit by commit. |
| **Adopted (in part)** | The row says which half is here. |
| **Adopted (independently)** | The behaviour exists here already. Nothing to take. |
| **Declined** | Deliberately not taken, for the reason given. |
| **Superseded** | Both parents fixed it; the row says which fix was taken. |
| **N/A** | A target or subsystem PodBox does not build. |
| **Postponed** | Applies, left for later. The row says what taking it involves. |
| **Inherited** | Arrived with a baseline. |

## Triage

First match wins.

| Upstream path | Default |
| --- | --- |
| `apps/plugins/` | **N/A**: there is no plugin system. Check first, though: several plugins became core screens. |
| `apps/` | **Port by hand** into `apps-ipod/`. A clean merge into `apps/` changes nothing, because nothing builds it, and that includes `apps/lang/english.lang`. Each `apps-ipod/` file names its upstream counterpart in a `was: apps/…` header line. |
| `apps/lang/` other than English | **N/A**. `apps-ipod/lang/english.lang` has diverged too far for upstream's translations to line up. Untranslated strings fall back to English, one by one. |
| `firmware/target/…`, `firmware/export/config/…` for other targets | **N/A**: only `ipod6g` and `ipodvideo` build. |
| `firmware/` core, `lib/`, `tools/` | **Adopt**, after checking `upstream-divergence.md` for a local change to the same file. A feature this fork declines has to be switched off in a config header, or the merge brings it in enabled. |
| `iap:` commits | Two transports, both built on both targets: serial iAP is `apps-ipod/iap/` (`IPOD_ACCESSORY_PROTOCOL`, port by hand), USB iAP is `firmware/usbstack/iap/` (`USB_ENABLE_IAP`, vendored libiap, merges). |
| `manual/`, `uisimulator/`, `android/`, `utils/`, `wps/`, other `themes/` | **N/A**. Mirrored so merges apply; `uisimulator/` is built for the simulator but unmodified. |

Before porting, check for a later upstream commit on the same function, since
upstream reverses itself (`git log --oneline <base>..rockbox/master --
<file>`). Where a cluster of commits converges on one design, port the net.

---

# Rockbox commit log

| Date | Upstream | Summary | Status | Note |
| --- | --- | --- | --- | --- |
| 2025-11-21 | `c2e1094383` | playback: reserve an aa slot for iap | **Adopted** | `MAX_MULTIPLE_AA` +1 under `USB_ENABLE_IAP`. |
| 2025-12-12 | `fad99773e3` | send iap status change notifications | **Adopted** | The `iap_on_*` call sites USB iAP needs to hear about every track, not just the first. The touchscreen hunk has no home here. |
| 2026-02-05 | `7eeb4e4302` | firmware: refactor CACHEALIGN_BITS/SIZE | **Adopted** | Compile-blocking. |
| 2026-02-12 | `76d63246c5` | playback: don't hardcode pcm sink in audio_set_playback_frequency | **Adopted** | Walks the sink's own rate list. |
| 2026-02-13 | `f343168051` | settings_list: apply playback freq changes only when sink is builtin | **Adopted** | The setting leaves an accessory's rate alone. |
| 2026-02-13 | `f87ff3a9b2` | playback: support non-builtin sinks in audio_guess_frequency | **Adopted** | With `76d63246c5`. |
| 2026-02-18 | `c199d9a369` | playback: fix single mode leaking next track before pausing | **Adopted** | As upstream's net state, which amends this commit. |
| 2026-02-19 | `3373ed6744` | playback: fix single mode with auto frequency switch | **Adopted** | With the above. |
| 2026-02-21 | `017dd72ff3` | plugins: convert all plugins to mixer API | **N/A** | No plugin system. |
| 2026-02-23 | `c86fd2318d` | retain file browser directory on reboots | **Declined** | Not wanted, and 116 lines into browser code PodBox has reworked. |
| 2026-02-23 | `e15451815a` | tagcache: prevent infinite scan/commit loop | **Adopted (independently)** | The same guard is here. |
| 2026-02-24 | `17edcbd42a` | talk: improvements in voicing "years" | **Adopted** | The `talk.c` half was the missing one. |
| 2026-03-02 | `eafcbd3fd6` | debug_menu: 2nd SD/MMC card only if NUM_DRIVES > 1 | **N/A** | Other targets. |
| 2026-03-25 | `6928581bf9` | open_plugin_import fails to import full path | **N/A** | No plugin system. |
| 2026-03-31 | `4b9c78e01b` | filetree: restrict keep_directory to Files menu | **N/A** | Follows declined `c86fd2318d`. |
| 2026-03-31 | `cb04b8167c` | pcm_mixer: introduce mixer_play_cbs | **Adopted** | Compile-blocking. |
| 2026-03-31 | `cfb01cfd58` | pcmbuf: remove pcmbuf_sampr | **Adopted** | Compile-blocking. |
| 2026-04-02 | `c765addd24` | eliminate default browser setting | **Declined** | Replaces the **Default Browser** setting with resuming the last browser used. PodBox keeps the setting. |
| 2026-04-07 | `5ac105c837` | tagtree: add "Show in Files" | **Adopted** | With the context-menu rework. |
| 2026-04-07 | `e405858b9e` | wps: replace "Open With"/"Delete" with "Show in Files" | **Adopted** | Same. `HOTKEY_OPEN_WITH` removed with the plugin system. |
| 2026-04-09 | `27ebdfcb25` | settings: fix mismatched resume setting variable types | **Adopted** | `last_screen` and `resume_modified` are `int`. `.resume.cfg` is text, so nothing migrates. Upstream's `(char)` cast in `root_menu.c` is dropped. |
| 2026-04-13 | `719f0f1a3b` | settings: move USB settings to their own submenu | **Adopted (independently)** | They are in **System > USB and Accessories** already. |
| 2026-04-13 | `e85f120190` | playlist_viewer: character-based Now Playing indicator | **Adopted** | |
| 2026-04-15 | `f4dc4d89dc` | imageviewer: hide info by default when loading | **Adopted (in part)** | Taken: the 250 ms grace before the decode progress dialog. Not taken: the `hide_info` setting; this viewer shows nothing during a slideshow already. |
| 2026-04-16 | `a1ccb79727` | pitchscreen: adjust keymaps for ipod and fiiom3k | **N/A** | No pitch screen. |
| 2026-04-16 | `cc7418dd8b` | dsp: add option to swap left and right channels | **Adopted** | Only the setting was missing. |
| 2026-04-16 | `fd7ae09e7a` | FS#13864: last char of folder/filename not voiced | **Adopted** | |
| 2026-04-21 | `9ac6edf750` | add panicf to plugin and codec API | **Adopted** | Compile-blocking. |
| 2026-04-24 | `2690418551` | imageviewer: use theme in all submenus | **Adopted (independently)** | `image_viewer.c` already has this shape. |
| 2026-04-24 | `c145d19e85` | gui: align display updates, reduce UI glitches | **Declined** | A dead end, superseded by `c0a8303a9c`. |
| 2026-04-26 | `5bbf1c8e5b` | tree: gui_synclist_scroll_stop on uninitialized list | **Adopted** | |
| 2026-04-26 | `6cf705886d` | skin: custom scrollbar OBOE | **Adopted** | |
| 2026-04-26 | `792a230c00` | FS#13877: use FONT_UI in the Equalizer sliders | **Adopted** | |
| 2026-04-26 | `bf0fa29a30` | WPS Context Menu configurable entry | **Adopted** | Since replaced: Now Playing's menu has a fixed row for every action, and only the hotkey is assigned. |
| 2026-04-28 | `7ab1a81806` | simple_viewer: use UI viewport and SBS title | **Adopted (in part)** | Taken: the `gui_synclist_scroll_stop()`, in `screens/playback/track_info.c`. Not taken: the theme enable/undo removal, since `view_text()` owns the whole screen here. The plugin halves are N/A. |
| 2026-04-29 | `121c65b32a` | FS#13857: keylock with USB (Fiio M3K) | **N/A** | Other target. |
| 2026-04-29 | `c41beebcda` | gui: delay updating SBS when setting list title | **Declined** | Cancels out with `160905b1b8`. |
| 2026-04-29 | `dbcee0deae` | gui: defer deadspace viewport update | **Adopted** | Refresh campaign, net state. |
| 2026-04-30 | `52edc2e069` | allow displaying the WPS/tree hotkey menu on hotkey press | **Adopted** | With the context-menu rework. |
| 2026-05-01 | `88d4903d10` | gui: fix "lock screens" making UI viewport disappear | **Adopted** | Refresh campaign, net state. |
| 2026-05-01 | `f886bfc572` | misc: GCC 16 + binutils 2.46 issues | **Adopted** | Compile-blocking. |
| 2026-05-02 | `83e55164f4` | gui: remove SBS lock/unlock redraw lag | **Adopted** | Refresh campaign, net state. |
| 2026-05-03 | `42841d493f` | gui: inbuilt statusbar: defer viewport update | **Adopted** | Refresh campaign, net state. |
| 2026-05-03 | `6d699f08f4` | imageviewer: fix incomplete previous commits | **N/A** | Hides an overlay this viewer never draws; the rest is `hide_info`, declined with `f4dc4d89dc`. |
| 2026-05-03 | `7e6ae1e0d8` | echoplayer: enable plugins | **N/A** | Other target. |
| 2026-05-04 | `1d5aa53321` | playback: don't switch to a sampr the sink doesn't support | **Adopted** | With `f343168051`. |
| 2026-05-04 | `89d24f3bd4` | list: fix GUI_EVENT_THEME_CHANGED timing | **Adopted** | |
| 2026-05-06 | `20194cb606` | gui: wps: render SBS and WPS in one batch | **Adopted** | Refresh campaign, net state. |
| 2026-05-06 | `7aca1d46b8` | quickscreen: fix flickering for GUI_EVENT_NEED_UI_UPDATE | **Adopted** | Viewports live in `struct gui_quickscreen`. |
| 2026-05-06 | `b4c308d698` | splash: rework word wrap, escape characters | **Declined** | 140 lines against PodBox's own dialog framing. Only two splash calls use escapes, both `\n`. |
| 2026-05-07 | `05f1a6605d` | gui: skin_engine: fix dirty & force_waiting across screens | **Declined** | A fix to the `c145d19e85` dead end. |
| 2026-05-07 | `ce403586e0` | playlist_viewer: loading splash after delay | **Adopted** | With `04e557898f`. A playlist taking over ~330 ms to load says so. |
| 2026-05-08 | `325a028af4` | properties: clear UI viewport at startup | **Adopted** | With `bc528c4079`, as one net. |
| 2026-05-08 | `ae871d25a9` | gui: skin_engine: reduce updates | **Declined** | A fix to the dead end. |
| 2026-05-09 | `bc528c4079` | properties: don't clear UI viewport for dirs | **Adopted** | Its `struct viewport` must stay `static`: the scroll engine keeps the pointer. |
| 2026-05-11 | `51abd937d5` | playlist viewer: retrieve track name id3 from db | **Adopted (independently)** | `playlist/viewer.c` tries tagcache first, unconditionally. |
| 2026-05-11 | `9bda6389ce` | quickscreen: fix UI update when USB connected | **Adopted** | |
| 2026-05-12 | `1c39495ec2` | playlist_viewer: simplify format_line | **Declined** | Refactor only. |
| 2026-05-16 | `21fe45caad` | splash: string split logic, tab justify | **Declined** | No tabs anywhere in the tree. |
| 2026-05-16 | `d8db60b34a` | splash: infinite loop when viewport too small | **Adopted** | |
| 2026-05-17 | `6e27ba80e4` | splash: trailing `\t` should not add spaces | **Declined** | With the splash chain. |
| 2026-05-17 | `d97e4425c6` | playlist_viewer: NULL instead of 0 in init | **Adopted** | |
| 2026-05-18 | `13a0e58b1c` | gui: usb_screen drawing adjustments | **Declined** | `screens/system/usb_screen.c` is rewritten and skinned here. |
| 2026-05-18 | `58f75311d8` | merge font_getstringnsize and font_measurestring | **Inherited** | Same contract; no `apps-ipod/` change. |
| 2026-05-19 | `0492021247` | fix yellow in 13a0e58b1c | **Declined** | With `13a0e58b1c`. |
| 2026-05-19 | `bf8328fbe0` | rbcodec: fix build failure with DEBUG but no LOGF | **Adopted** | Compile-blocking. |
| 2026-05-21 | `04e557898f` | playlist: delay loading splash when adding indices | **Adopted** | |
| 2026-05-21 | `ae17d606be` | playlist_viewer: UI feedback when loading is delayed | **Declined** | Changes `playlist_viewer_init()` and buffer sizing PodBox has changed. |
| 2026-05-22 | `edecad823e` | gui: list-skinned: fix scrollbar lag | **Adopted** | |
| 2026-05-23 | `6a252576f5` | bookmark: stop scrolling for skinned context menu | **Adopted** | |
| 2026-05-23 | `eb6746c1d6` | albumart: fix warning with GCC16 | **Adopted** | Compile-blocking. |
| 2026-05-24 | `c0a8303a9c` | gui: simplify screen updates | **Adopted** | The anchor of the refresh campaign: `skin_update()` marks dirty, and one place flushes at the end of an action. Three deviations a merge lands on: flush inhibition is kept, in `viewportmanager_update`, so `action_userabort()` cannot paint the status bar over a progress splash; lists keep a partial `update_viewport()` path, with `skin_is_dirty()` clearing as it reads; and the flush sends only the regions repainted. A screen that draws with no action following must call `skin_flush_dirty()`. |
| 2026-05-25 | `21e9d3f449` | Hotkey Tree shares code with WPS Context | **Adopted** | With the context-menu rework. |
| 2026-05-25 | `e471fe4115` | FixRed: Tree Hotkey without HAVE_HOTKEY | **Adopted** | |
| 2026-05-26 | `239ba599fd` | FS#13908: hotkeys not saved when language changes | **Adopted** | |
| 2026-05-26 | `2a29dedeb6` | gui: skin_display: draw album art first | **Adopted** | So a mask can be drawn over it. |
| 2026-05-27 | `018994e8c7` | gui: skinned lists: fix off-screen selection | **Adopted** | Refresh campaign, net state. |
| 2026-05-27 | `0c464c3d49` | gui: list-skinned: scrollbar not disappearing | **Adopted** | |
| 2026-05-27 | `358c6056ef` | gui: skinned list: set cfg to NULL when toggling theme | **Adopted** | |
| 2026-05-28 | `160905b1b8` | gui: list: update skin in gui_synclist_set_title | **Declined** | Cancels out with `c41beebcda`. |
| 2026-05-28 | `35270d08e9` | bookmark: stop scrolling when leaving select screen | **Adopted** | Without upstream's brace de-nesting. |
| 2026-05-28 | `3b2555bd4d` | onplay wps context menus cleanup | **Adopted** | With the context-menu rework. |
| 2026-05-28 | `9f20c45a5e` | properties: fix stack overflow in db | **Adopted** | Lands on `screens/browse/browser_db.c`. |
| 2026-05-29 | `3507f32d01` | properties: further reduce stack pressure | **Adopted** | |
| 2026-05-29 | `f0d3d76b26` | gui: list: clear skinlist cfg when selected_size isn't 1 | **Adopted** | |
| 2026-05-31 | `892fbe8d8f` | action: touchscreen: fix stuck repeated state | **N/A** | No touchscreen. |
| 2026-06-01 | `d54b9e6f8d` | chore: remove all vestigial CVS `$Id:$` tags | **N/A** | Cosmetic; inflates the diffs of the commits around it. |
| 2026-06-02 | `a39e4f2a06` | skin_engine: get rid of skin_unload_all | **Adopted** | |
| 2026-06-03 | `78ec149555` | allow softlock in additional screens | **N/A** | No software keylock; `ALLOW_SOFTLOCK` is 0. |
| 2026-06-03 | `85adf518ac` | shortcuts: go to WPS for ACTION_TREE_WPS | **Adopted** | Needed with `e6b4ec81ff`: `screens/shortcuts.c` would otherwise read `-2` as an index. |
| 2026-06-03 | `e6b4ec81ff` | simplelist: support ACTION_TREE_WPS | **Adopted** | Simple lists run in `CONTEXT_TREE`, so held LEFT/RIGHT scrolls a long row. One deviation: PLAY returns `-2` only where `simplelist_info.wps_on_play` is set, because most simple lists have no `GO_TO_*` to return. Held PLAY is `ACTION_NONE` in every list context, so stop is held PLAY on the playing screen only. |
| 2026-06-04 | `0836ebbd45` | shortcuts: 'File' shortcuts fail when dir filter set | **Adopted** | |
| 2026-06-05 | `1add6b0dd5` | shortcuts: eliminate unnecessary nesting | **Declined** | 477 lines with no behaviour change, against a file that differs throughout. |
| 2026-06-05 | `74905f4796` | skin_engine: remove get_skin_filename call | **Adopted** | |
| 2026-06-11 | `4d773a3329` | onplay wps context menu plugin item namebuf | **N/A** | No `HOTKEY_PLUGIN`. |
| 2026-06-12 | `a824085057` | skin: add %pX tag for time-based playlist progress | **Adopted** | From upstream's current file. Inert until a theme uses `%pX`. |
| 2026-06-14 | `58ce77fbe2` | tagtree: letter menus voiced with talkmenu off | **Adopted** | |
| 2026-06-17 | `d737cbb931` | Sansa As3525 debug menu scroll buttons | **N/A** | Other target. |
| 2026-06-19 | `81962808a2` | use core_alloc for Radio Presets | **N/A** | No radio. |
| 2026-06-24 | `0e3355de50` | keyboard: fix RTL (Hebrew/Arabic) on-screen keyboard | **N/A** | PodBox's keyboard is its own click-wheel screen. Whether it handles RTL is untested. |
| 2026-06-27 | `3cd286d8f8` | metadata: add audio_fmt to get_metadata_ex | **Adopted** | Compile-blocking. |
| 2026-06-27 | `3e08b86e4b` | FixRed for %pX: checkwps, ATA builds | **Adopted** | With `a824085057`. |
| 2026-06-28 | `24b0254d96` | metadata.c small cleanup | **Adopted** | Compile-blocking. |
| 2026-06-30 | `d87755c535` | FS#13944: FONT_UI loads last loaded font | **Adopted** | |
| 2026-06-30 | `f4e9ba7f17` | FS#13943: single mode tracks under one second don't play | **N/A** | Reverted upstream by `ddc31e8ddc`. |
| 2026-07-02 | `ce88de54b8` | hosted: fix USB mode not initialized | **N/A** | Hosted targets. |
| 2026-07-02 | `ddc31e8ddc` | Revert FS#13943 | **N/A** | |
| 2026-07-03 | `f11c89aae2` | usb: fix usb mode on DX50/DX90 | **N/A** | Other targets. |
| 2026-07-15 | `943b73851e` | playback: prevent crossfade of new track after pause | **Adopted** | |
| 2026-07-21 | `ea775fa501` | hibyr1: add USB DAC scaffolding | **N/A** | Other target. |
| 2026-07-26 | `31dfd5da2e` | playback: add Playlist Single Mode option | **Adopted** | The enum value is appended, so stored settings keep their meaning. |
| 2026-07-26 | `4f6aac445f` | hiby: raise plugin buffer to 2MiB on 64MB targets | **N/A** | Other target. |
| 2026-07-27 | `5f129ef299` | tools: mkinfo handles echor1 symbols | **Adopted** | Inert on these targets; `rockbox-info.txt` is unchanged. |
| 2026-07-28 | `c54dddc2ac` | playback: fix Playlist Single Mode pause behavior | **Adopted** | Verified on 5G. `single_mode_get_id3_tag()` has no Playlist case and returns `NULL`, which the tag comparison reads as "pause", so Playlist mode is answered before it. A new `single_mode` value needs the same, or it pauses after every track. |
| 2026-07-29 | `3af4e20792` | skin_engine: fix div by 0 for `%pP` tag | **Adopted** | Both halves. One deviation: in `draw_progressbar()` a list scrollbar with nothing to scroll clamps to a full bar, where upstream clamps every bar to empty. |
| 2026-07-29 | `58d4d2b221` | desktop: drop the 'version' fields | **N/A** | `utils/`. |
| 2026-07-29 | `d42dcdcba2` | rbutilqt: Apple code signing ID from the environment | **N/A** | `utils/`. |
| 2026-07-30 | `db87622e7d` | fix yellow in 3af4e20 | **N/A** | A warning in a declaration shaped differently here. |
| 2026-07-30 | `1007216fc4` | FS#13961 add audio status, file_attr constants to lua | **N/A** | No lua. |
| 2026-07-30 | `e764656ab7` | allow customizing EQ filter types | **Adopted** | `screens/settings/eq_settings.c` ported by hand. The old setting names survive as `F_DEPRECATED` entries, so an older preset still loads as the filters it meant. |
| 2026-07-30 | `b5d512c409` | iriver H300: fix remote-hold boot entry | **N/A** | Other target. |
| 2026-07-31 | `511d4dd90b` | FS#13876 strcasestr doesn't finds utf8 characters | **Adopted** | `-Os` builds the branch that was broken; database text search showed it. |
| 2026-07-31 | `94ce143e06` | translation updates (english-us, polski, slovak) | **N/A** | Translation. |
| 2026-08-01 | `00bf7f97ba` | rbutil: support building with QT 6.6 | **N/A** | `utils/`. |
| 2026-08-02 | `104f57252b` | iap: increase the IAP thread's stack from 6K to 8K | **Superseded** | By RockPod `99b21cd`'s 12K, which is measured. |
| 2026-08-02 | `aa99dc51c1` | translation updates (chinese-simp, moldoveneste, romaneste) | **N/A** | Translation. |
| 2026-08-02 | `ab863dc40c` | iap: clean up use of logf.h | **N/A** | This copy has neither the include nor the macros. |
| 2026-08-04 | `b4db6ffbff` | FS#13971 updated Italian translation | **N/A** | Translation. |
| 2026-08-04 | `1b6767a7d7` | FS#13972 fix crash creating voice files under Windows | **N/A** | `utils/`. |
| 2026-08-04 | `a467bfc55f` | FS#13972 improve rbutil SAPI5 stability | **Adopted (in part)** | `tools/sapi_voice.vbs` only. |
| 2026-08-05 | `20c763ff89` | FS#13970 lcd_drawline() different depending on drawing direction | **Adopted** | With `dcdb539ca5`, which rewrites it: take both or neither. |
| 2026-08-05 | `dcdb539ca5` | FS#13970 lcd_drawline() … try#2 | **Adopted** | |
| 2026-08-05 | `b217a55059` | ipod6g: add inline earphone remote support | **Adopted (in part)** | Working on a 7G. Five local changes hold it up, and a merge can revert any of them silently: four are rows in `upstream-divergence.md`, and the fifth is the multimedia key handler in `default_event_handler_ex()` (`system/shutdown.c`), without which nothing acts on the keys. Not taken: `mikey_set_mic_capture()` and `manual/`. The 5G has no mic line for a remote. |
| 2026-08-05 | `290b06c869` | plugins/fft: do not starve other threads | **N/A** | No plugin system. |
| 2026-08-05 | `20f4f9539a` | hiby: usb dac: fix crackling from sample rate mismatch | **N/A** | Other target. |
| 2026-08-06 | `2d2b03d314` | build: bundle the main .map files into the zip | **Declined** | ~4 MB on the player at every sync. `release.sh` attaches each build's map to the release instead. The block is replaced by a comment in `tools/buildzip.pl`, so a merge conflicts there. |
| 2026-07-30 | `4f65dfa649` `eecd4ec98b` `842492d77b` | hiby: r1_patcher pack/unpack split, SD hotplug, macOS | **N/A** | Other target. |
| 2026-07-31 | `21d48d5ae3` | iap: improve `IAPGeneralCommandID_RequestIPodName` | **Adopted (in part)** | Every transport takes the name from one copy of `/.rockbox/playername.txt`, read at boot by `iap_player_name_load()`, and a missing, empty or model-name file is set to `PodBox`. libiap asks `iap_platform_get_ipod_name()` instead of reading the file, so a merge touching that case conflicts. |
| 2026-08-02 | `49600dd77c` | filebrowse.lua sort by type; `.bmp`, `.mod` as known filetypes | **Declined** | `.bmp` stays an image so the image viewer opens it; `.mod` means nothing on either player. The rest is lua. |
| 2026-08-07 | `85c1ff8667` | build scripts: make reproducible builds possible | **Adopted (in part)** | With `SOURCE_DATE_EPOCH` exported, two builds of one tree give the same `rockbox.bin`. The `lang.make` hunk is mirrored into `apps-ipod/lang/lang.make`. `REPRODUCIBLE_ZIP` needs `strip-nondeterminism`, which the build server lacks. |
| 2026-08-07 | `f44bf5c66d` `0db3308e43` | translation updates (russian) | **N/A** | Translation. |
| 2026-08-09 | `21e95258f2` `0726ec9351` `612453da48` `eded05f0cb` | rbutil: SAPI5 test output, voice/talk responsiveness, talk exclusions, Italian | **N/A** | `utils/`. |
| 2026-08-09 | `233ea05ea2` `fae5c8d067` | x1000: NAND init guard, don't close fd 0 on a failed backup | **N/A** | Other target. |
| 2026-08-09 | `6ad1fd074a` | usb: acknowledge SET_LINE_CODING in the serial driver | **N/A** | `USB_ENABLE_SERIAL` is off on both targets. |
| 2026-08-09 | `a13368d0d6` | axp2101: fix the enable test in `axp2101_supply_get_voltage()` | **N/A** | Other target. |
| 2026-08-09 | `ef20bc4c78` | usb: keep the USB Serial setting across connects | **N/A** | As `6ad1fd074a`. |
| 2026-08-11 | `444c9ce4bd` | manual: add touchscreen settings section | **N/A** | |
| 2026-08-11 | `51d7d56803` `459c5e7937` | ap80max: new hosted port, then moved to the 'unstable' list | **N/A** | Conflicts in `wps/WPSLIST`, whose blocks this fork deleted: keep ours. |
| 2026-08-11 | `fd8d6f10a1` | synopsys-dwmac: bugfixes | **Adopted** | With `b616047311`, which corrects it. The 6G's USB driver; the sound card relies on both. The driver carries this fork's host mode, so later upstream changes to it conflict. |
| 2026-08-13 | `0ca22b9a71` `814747492c` `a89e1f999d` `c93c7bfdcb` `0e0982cb29` `7e53e85cb2` `9641d54fee` | touchscreen: flick detector and kinetic scrolling v2/v3, plus two build fixes | **N/A** | All inside `HAVE_TOUCHSCREEN`. |
| 2026-08-14 | `0b52c28933` | dircache: use alloca to avoid VLA in struct extension | **Adopted** | |
| 2026-08-14 | `9a7ffac2e4` `8f8a0e5230` | pcm_sink: per-sink swvol/hwvol selection | **Adopted** | Both targets resolve to `PCM_SINK_HWVOL`, as before. |
| 2026-08-14 | `df85814e74` `9a80f5af55` `83d6948301` | erosqnative: runtime hwvol on es9018k2m, plus documentation | **N/A** | Other target. |
| 2026-08-15 | `b616047311` | usb-designware: fix ISO frame scheduling | **Adopted** | The other half of `fd8d6f10a1`. |
| 2026-08-16 | `8cfa4bfd8c` | quickscreen: update SBS after each button press | **Adopted (in part)** | Guarded on `button != ACTION_NONE`, or the bar repaints five times a second while the screen is open. |
| 2026-08-16 | `be62759005` | quickscreen: fix MIN_LINES off-by-one | **Adopted** | |
| 2026-08-16 | `cacbd9aad2` | skin_engine/quickscreen: unused code, comment, naming | **Adopted (in part)** | Taken: the dead prototype, and `skin_load()` made static. Not taken: the reflow. |
| 2026-08-18 | `b621a519e2` `f69ee23fa1` `11817f99f8` | stm32h7 sdmmc: bus-frequency helper, CMD12 ordering | **N/A** | Other target. |
| 2026-08-19 | `2c5482cab9` `e3f622a851` | splash: iPod reFresh colour workaround made pixel-format independent | **N/A** | `widgets/splash.c` has no such workaround. |
| 2026-08-13 | `789d796120` | quickscreen: make %QT hide built-in UI | **Adopted (independently)** | As `eaa80e9feb`, wider: any `%Q` tag in any skin stands the built-in layout down. |
| 2026-08-15 | `30a5f1d858` | quickscreen: redraw only the relevant viewports | **Adopted (in part)** | Only the built-in layout uses it, which draws under themes without `%Q` tags. `quickscreen_update()` also checks for a skinned quickscreen; the icon reflow is not taken. |
| 2026-08-16 | `50b13493d2` | skin_engine: make skin file type available to parser | **Adopted** | Merge-blocking: CheckWPS, which builds here, calls the new signature. |
| 2026-08-17 | `3d44fe94f3` | skin_display: simplify skin_wait_for_action | **Declined** | A simplification. Its behaviour changes need the FM screen or `NB_SCREENS > 1`. |
| 2026-08-17 | `9cd4352256` | quickscreen: fix missing redraw for QS_VOL action | **Adopted** | |
| 2026-08-19 | `9039355bf8` | timeout: include `<stdint.h>` for intptr_t | **Adopted** | |
| 2026-06-26 | `2be2aeb2a2` `0e2a3cc0c6` `4d3c7aed03` `9cef2a3aef` `ce47229857` | 3DS: circle pad, software tone controls, clean power-off, touchscreen gating, data directories | **N/A** | Other target. |
| 2026-07-25 | `ec59f570dd` | keyboard: point-mode virtual keyboard for touchscreens | **N/A** | Touchscreen only. |
| 2026-08-15 | `c04c2c3e0b` | FS#13892: voice feedback in the Cuesheet browser | **Adopted** | The directory is cut with `strmemccpy()`; upstream's `snprintf()` return puts the NUL past what was written. |
| 2026-08-15 | `aeaee5da45` | voice.pl: extract PERFORMER and TITLE from cuesheets | **Adopted** | |
| 2026-08-17 | `1f1db58d44` `afe5e7191d` `bafcb38ec9` `cdad8cde64` `94a0fe608a` `5e71adddf9` `69a36026f8` `a95f9debb2` `99c18f336c` | sdmmc: SCR in `tCardInfo`, cache-buffer helper, CMD23, activity LED, generic polling helper, init cleanup, single-block timeout quirk | **N/A** | Both targets are `STORAGE_ATA`. |
| 2026-08-18 | `f40cae6cdc` | x1000: rewrite the SD driver using sdmmc_host | **N/A** | Other target. |
| 2026-08-19 | `a8f8aa40b9` | lastfm_scrobbler: fetch rbversion from the plugin API | **N/A** | No plugin system. |
| 2026-08-22 | `7fef95dc08` | warble: fix the build on targets with HAVE_RECORDING | **Adopted** | Inert: `HAVE_RECORDING` is off. |
| 2026-08-22 | `5d016a2c04` | fix building Warble when configured as the iPod Video | **Adopted** | Inert. |
| 2026-08-25 | `3f1ec2385f` | FS#13988: Hungarian translation update | **N/A** | Translation. |
| 2026-08-25 | `fd2b070bb1` | FS#13984: Rockbox Utility SAPI5 voice volume control | **Adopted (in part)** | `tools/sapi_voice.vbs` only. |
| 2026-08-28 | `8536d981a8` | checkwps: print the file name extension instead of "WPS" | **Adopted** | Conflicts in `tools/checkwps/checkwps.c`: take upstream's `parsed OK` line and keep this fork's `--viewports` block after it. |
| 2026-08-28 | `70fd3e1f1e` | ipodcolor: fall back to UDMA 1 | **N/A** | The 5G keeps UDMA 2. |
| 2026-08-28 | `28e5a125ab` | configure: macos: fix checkwps error messages | **N/A** | macOS only. |
| 2026-09-11 | `b7fe01393a` | usb-drv-arc: defer SET_ADDRESS until status completion | **Superseded** | The fix this fork carried as `0f1436aea2`. Both replaced by `841007dfa1`. |
| 2026-09-20 | `841007dfa1` | usb: let controller drivers handle SET_ADDRESS requests | **Adopted** | It broke hosts that send `SET_ADDRESS` first. Fixed here (`a0103fa46a`); see `upstream-divergence.md`. |
| 2026-09-20 | `9aa2d7fe94` `d1fab121f8` | usb: accept a replacement SETUP; usb arc: flush both EP0 directions when SETUP replaces a transfer | **Adopted** | |
| 2026-09-20 | `63978def70` `b1385d831e` | usb arc: discard stale transfers and audio work on bus reset; reset data toggles when clearing halt | **Adopted** | |
| 2026-09-20 | `3bd18f5a44` | usb iap: correct sample rate descriptors and packet cadence | **Adopted** | |
| 2026-09-20 | `404e2c7626` | usb: validate configuration descriptor indices and failed drivers | **Adopted** | The driver `driver_to_leave_out()` drops is now absent from the descriptor too. |
| 2026-09-17 | `6958f6638e` `93b49594d5` | usb storage: report read-only drives as write protected; fix BOT residue, rejected commands and ATA IDENTIFY | **Adopted** | Conflicts beside this fork's unsupported-LUN sense code: keep both. |
| 2026-09-21 | `2b664d6025` `e2ee665cce` | usb: preserve exclusive storage across repeated configuration; defer commands until the storage handover completes | **Adopted** | Conflicts in `usb.c`: this fork's insertion record stays first. |
| 2026-09-03 | `3a57f2f721` `861e53095f` `98a55f623b` | Add "rbfs" prefix to native filesystem functions | **Adopted** | `filesize()` is `ffilesize()`; `apps-ipod/` and `tools/soundscan/` follow. |
| 2026-09-23 | `bd615cf125` | Have audio_hard_stop() kill the PCM output path entirely | **Adopted** | |
| 2026-09-23 | `9101f35519` | ROLO: get rid of redundant call to audio_hard_stop() | **Adopted** | Both callers here stop audio first. |
| 2026-09-09 | `f2985dc8a2` | option_get_valuestring: fix trailing whitespace for UNIT_INT | **Adopted** | |
| 2026-09-04 | `569c2a53c8` `7e3782868c` | quickscreen: string size in the UI viewport's font; icon x-position off-by-one | **Adopted** | |
| 2026-08-24 | `8eefac3638` `81cf120983` `1a37ac8568` `da207d6067` `10ec9bd530` | quickscreen: prevent out-of-bounds viewports, always refresh SBS when leaving, refactor quickscreen_fix_viewports | **Adopted (in part)** | As one net port. The layout keeps every text viewport inside a UI viewport of any size, which matters because themes shrink it to hide this screen — Themify_2 uses a 30×30 one. Leaving always refreshes the status bar, and the browser and playlist viewer no longer make up for it. Not taken: the renames, `FOR_QS_ITEMS` and the `setup()` split. The viewports are still laid out under a skinned quickscreen, so its draw and cleanup never read uninitialised ones. |
| 2026-09-15 | `dc37bb1ba0` | tagtree: warn if tagnavi.config is missing instead of freezing | **Adopted** | As `browser_db_ready()`, checked in `root_menu.c` before each way into the database browser. |
| 2026-08-27 | `d2ae775f0a` `27332d64ad` `76a2fdfc1f` | ipod6g: composite video output driver and setting | **Adopted (in part)** | The driver, as the 6G half of **TV Out**: its framebuffer is taken only while the picture is on, and the picture can be 1x. Not taken: the Off/Auto/On setting, whose Auto missed the dock too often; **TV Out** has a Turn On/Off action instead, never saved, beside **Size**. |
| 2026-09-05 | `e0136bc7f4` `d27af08ff6` `29eef25ac7` | ipod6g: hardware H.264 video playback | **Declined** | The player is a plugin. Nothing calls the VPU drivers, so the link drops them. |
| 2026-09-11 | `b18f5d6d65` `d514ee9282` `9e7b81f269` `f26c9557c2` `8eb6b05945` `31f2a27f1e` `08d3332edf` `0c4345475a` `ae223933bf` `9a972e7f51` `0918a068eb` `07557038b4` `ff762858c7` `7b4d1a7f75` `da9df96c30` `40fdf6ac11` `a51adaac4f` `93d564426b` `5a6935047e` `b12ef5e6f8` | opus: ARM kernels, IRAM placement on PP5022, decoder without the encoder | **Adopted** | |
| 2026-09-05 | `064c165367` | libm4a: handle sparse chunk maps and video-first MP4 | **Adopted** | |
| 2026-09-19 | `305acca1f0` `af9b65485b` | dsp: `.type` on ARM asm; build: `-mthumb-interwork` moved into configure | **Adopted** | |
| 2026-09-08 | `190822f261` | firmware: limit system_memory_guard() to coldfire targets | **Adopted** | |
| 2026-09-12 | `57a91121f6` `a7ab67f459` `2507be9af2` `1784c9b8a7` `45bd2b970b` `284af2aee8` `2ec4760117` `a3e93c496e` | plugin API and plugins: ACTIVITY_UNKNOWN hack, backlight_on_button_hold, keyremap, lastfm, disktidy, lua | **N/A** | No plugin system. |
| 2026-09-19 | `34a18e7616` `76f8925d23` `e4c010be98` `1ad17c9b57` `66bc0728d5` `2adcfa08cf` `aed1945c5d` `b58c7505a0` `4dad9a0489` `9ee5873770` `01925dd5d0` `00829f2258` `413f17b8ce` `bd24fddb7e` `af2a3b74f4` `bdbbb753c5` | iPod Nano 3G port, its tools and its bootloader QR code | **N/A** | Other target. The S5L87xx bootloader the 6G shares carries these commits, but their QR code and NAND check build only for the Nano 3G. |
| 2026-08-31 | `e498c0171a` `94d422f1c4` `20fa5f017d` `c6abf3382a` `4e4198af7a` `5448dd99a3` `44e7c009ae` `d23a19dc2d` `387b36fab7` `f349e85154` `9d86c9b201` `8ad69d6649` `376db9bf5b` `4f54dbec79` | 3DS, iriver, as3525, iBasso, erosq, ingenic, sdmmc_host, HiBy, touchscreen | **N/A** | Other targets. |
| 2026-09-08 | `dd164cadb1` `0a0b877dc2` `3e996ec73e` `6719578e29` `7f01029439` `cbaf66f372` `d43cc0e829` | jztool, ingenic usbboot, rbutil, theme editor | **N/A** | `utils/`. |
| 2026-08-30 | `95e9d227aa` `420537c864` `cbd8b68e06` | manual | **N/A** | |
| 2026-09-21 | `be35fdfe1a` | CREDITS | **N/A** | |
| 2026-09-27 | `636ae404f7` | forum URL | **N/A** | |
| 2026-08-31 | `3664373ce7` `8e965d9159` `a70f30adf1` `54b26ac9f1` `a967c5a018` | translation updates | **N/A** | Translation. |
| 2026-09-27 | `2745e0b973` | FS#14011: Handle usb hosts whose first request is SET_ADDRESS | **Adopted** | Upstream's version of this fork's `a0103fa46a`, which it replaces. The `usb_log()` line stays. |
| 2026-09-25 | `9bcdd30293` | usb_storage: flush storage when the host stops or ejects the unit | **Adopted** | |
| 2026-10-07 | `e61aa0cd37` | usb_storage: allocate the buffer at the storage handover | **Adopted (in part)** | `GET_MAX_LUN` from the control buffer, and the handover split. The buffer is still claimed at boot, so `usb_storage_init_connection()`, run at `SET_CONFIGURATION`, primes the endpoint at once. |
| 2026-10-03 | `a81fd7b77f` `04ecb3c645` `330236911b` `0ed3734e5e` `374f7c0334` `ccd9f7db7e` `aaa87a4d8e` `28b4225021` `eb884aba46` `339a4a061a` `640a002b1c` `5b91d79982` `6fa80f24ce` `b15d54d852` | flac: robustness fixes and ARM assembly for the Rice reader, decorrelation and the LPC filters | **Superseded** | Upstream's 64-bit LPC kernel replaces this fork's `lpc_decode_arm_wide()`; `flac_lpc_32()` still runs it 1024 samples at a time with a yield between. The ARMv5E narrow kernel is not wired. |
| 2026-10-14 | `c47b2e1be2` `8f38274e90` `b6b2d95309` `15eec82d8f` `deaef503bb` `e45936397e` `5d8ce62b45` `aa7ebbe057` `a6b7321d9f` `4502948cd8` `6ffbee954b` `fb2ee6c08f` `11b12894ad` `9477e371a3` `d084219b9a` `34666474b8` `2890d4a40d` `f1d7ae3bbf` `1bae7e0e0a` `b7170e03c4` `8667af5cd7` `b8861e3f09` `3966b420a3` `02d5520c5f` `fc1d445d69` `619f2f1093` `5880b6111c` `8194d51c49` `eb4cad5208` `e2f6ada2c1` | opus, wma, wmapro, vorbis, atrac3, libdemac, a52, libtremor, DSP and metadata fixes | **Adopted** | |
| 2026-10-11 | `f4c7e8b595` `e9ab4ab222` `f159003ddb` `f282ae203a` | Support DSF, DFF, and SACD playback | **Adopted** | `.dsf`, `.dff` and `.iso` join the file browser's audio types. |
| 2026-09-30 | `89c38484ea` `2bb498b963` `c12f6ebacd` `b897766a7a` `0e50ed3c43` `e32bfaadb1` `142a6fbb39` `9936e65e6d` `5c74d20bce` `1488b30c62` `e430ecb607` `dcee3ce62f` | jpeg, jpegp: per-scan Huffman and per-component quant tables, RGB, 1x2/2x1 chroma, 16-bit quant tables, damaged files | **Adopted** | Into `draw/jpeg_load.c` and the image viewer's decoders. The progressive decoder takes the table, RGB and SOF1 fixes, and refuses chroma other than 1x1. jpegp keeps its own end-of-file handling and takes the checks it lacked. `89c38484ea` was already here. |
| 2026-10-12 | `0a310d469c` `07d875ff74` `680ba7e88a` | qsort alignment, thread null pointer, `ata_set_phys_sector_mult()` for ATA only | **Adopted** | |
| 2026-10-14 | `afe91f1dfb` `85f2d4613e` `e5092187c5` | xoroshiro64** PRNG, periodic reseed, `prng_newseed()` | **Adopted** | |
| 2026-10-13 | `2cb8e24519` `0ee5442559` `17e1765eef` | apps: seed with `prng_newseed()`, no manual reseeding | **Declined** | `apps-ipod/` still seeds with `srand(current_tick)`, which the new generator takes as it took the old. |
| 2026-10-10 | `ecdeb02dda` `5a0fc3c6e9` `5fedaa2095` `d56211c7fc` | 44.1 kHz floor when guessing the frequency; empty database paths; talk shut-up on disable; close the playlist at shutdown | **Adopted** | |
| 2026-10-14 | `f2eaa15ac2` | settings: list padding and separator height are theme settings | **Adopted (independently)** | |
| 2026-10-13 | `f36a79fe80` | database: remove an unnecessary function wrapper | **Declined** | A rename; `check_deleted_files()` has its own callers here. |
| 2026-10-07 | `7d090f24b9` | skin_engine: hold option for the peak meter bars | **Adopted** | |
| 2026-10-07 | `a3227cadb5` `da4c218046` `13553bda06` `136e6b9953` | recording screen tags, FM screen, recording monitor | **N/A** | Neither player records or has a tuner. |
| 2026-10-02 | `c0ae6c7cd1` `9910b2aebf` | FS#14019 outdated binary language files, and its revert | **N/A** | Cancel out. |
| 2026-10-07 | `152c348537` `5dc5c4a06c` `025284d95a` `90506b8808` `bef221afd7` `9d3d2c6e67` `7ba413d87d` | checkwps: validate theme cfg files | **Adopted** | `stubs.c` checks a cfg line's setting name, not its value. Run on a `.cfg` from the theme's root folder. |
| 2026-10-13 | `e9a6b58870` `0b2caf7338` `5f96d3f163` `39cc4a7605` `cc362a8ecd` `279e8524a6` `60935805a9` `82c5015209` `ca26081e58` `23f1f294b5` | toolchain, configure, buildzip, root.make, convbdf | **Adopted** | |
| 2026-10-05 | `b0ad97add8` `59f15ca630` `4c78e98461` | wpsbuild and cabbiev2 | **N/A** | `wps/`. |
| 2026-10-14 | `f5076456fe` `4dcb5bae9d` `d3893ead3a` `98f162b212` `8a53c15d1c` `0dc08e53a9` `2190a31dac` `f7655e226c` `a35f344eef` `c922ef98c3` `a33b0c7360` `3fbf975ecc` `3689292b28` `e1a18fa15c` `34368013c1` `bbe37187d8` `67ba9c3121` `19caf27567` `89e9ade855` `79329c8f7c` `475b4629b6` `70c546113d` `0e1952a4d1` `53bc6abc97` `c3356ac35f` `d8f099f937` `455b1bcbf8` `f428c491d1` `a0c1085f3f` `0db035d231` `6bf3eaff41` `efde59472e` `16492de569` `e83b7d6dc4` `c453f4fa8f` `01d18e42a9` `3b142f45ce` `2ce1cdcd8e` `17db971b66` `7e9d621f29` `cc7d8d07b2` `ae6c5eb8a8` `9605950788` `8dcf743951` `21d5dacdb8` `8eb47f474b` `5249466cc4` `5c5dac2dbc` `3fa27091f3` `69af17695d` `6350d3f7a0` `f61d379824` `ce968e7da1` `361913fdd2` `4b8ea97fa9` `31fac4c400` `9ce3fca4cb` `c3a62cee96` `406a28cc6a` `1669e49cd7` `776fe2ad9c` `aba3fe1d57` `be0153afbd` `cf204e59ce` `af9a81f5f6` `ef1b9d1984` `fd35cb31e4` `0d117dc62c` `c4ca7d2a97` `2b12d568ff` `19b16908a0` | rk27xx and YP-CP3, YP-R0, imx233, x1000, 3DS, iPod Nano 3G, e200R, HibyOS, iriver | **N/A** | Other targets. |
| 2026-10-12 | `e2efcb906a` `88f3d21890` `e28511a757` `626643b46d` `41be2016b8` `8036fda6f0` `860582a63a` `2facad7424` `966c1d7650` `eb39277d4a` `cea6fca67b` `2bef3237d2` `298d4a33ee` `246cde74df` `2fe4ab78e3` `a3fe0b12c2` `78a846dd52` `add3bb52b3` `3e02b10217` `a5f7d24290` `b11962221b` `d04b94f443` `a83ba8e5d8` `3b12c2b1c0` `26b67894d8` `683ef36238` `bbe7fb80bd` `418900340c` `8e0acd43f8` `6fd75b7ae0` `0be16b9349` `1f2e5488a7` `79e444d067` `76643a105e` `9b8f375d53` `65bfcd6e45` `ba6b252238` `8161720426` `212bb63ee4` `2986176bcb` `b3882fc65b` | `utils/`, manual, docs | **N/A** | |
| 2026-10-14 | `d94e41bade` `02f54fc3a8` `f86be7dc42` `1896c2128b` `e27fb9a9f0` `4c08906670` `303c534022` `853274937c` `73b1afabd3` `49b4d8f2c9` `27a8ca3f55` `b34fcd602a` `b819e91000` `975d0519a2` | plugins | **N/A** | No plugin system. |
| 2026-10-14 | `583f27d5e5` `3c09d4570f` `9ab4bdcf91` `f012c09eed` `bfab6a2276` `265cf7ac92` `50d8c4a58e` `70c5a4e9e9` `616989f6c4` | translation updates | **N/A** | Translation. |
| 2026-10-15 | `9046e11eb2` `3389c23a6e` `c883dcb3da` | random: reseed interval, no recursion on a reseed | **Adopted** | Fixes the fixed-seed bug this fork had fixed in `srand()`; `random.c` is upstream's again. |
| 2026-10-15 | `0a69183d0a` | random: `prng_init()` at startup | **Adopted** | Called from `apps-ipod/main.c` after `powermgmt_init()`. |
| 2026-10-14 | `b419232ac2` | libmad: 16-bit window synthesis for ARMv5E | **Adopted** | The 6G only; the 5G is ARMv4 and keeps the old synthesis. |
| 2026-10-06 | `7dc8b8d762` `183518be73` | libm4a: seeking fits in 512 KB | **Adopted** | |
| 2026-10-15 | `6fc41f1680` `02b9ece11f` `5af6242f1c` `81ad6a6c6d` `64c63cbaf4` | opus Ogg buffers, vgm inflate and bounds, bidi Rumi numerals | **Adopted** | |
| 2026-10-18 | `372dfb7202` `70be6700b8` `6249ed203a` `416f52e075` `8ac8341ba4` `34bdb62f7a` `c253261370` `f684d3ba6a` `7c3ab0e6cd` `4e6b7cd683` | checkwps: asset validation, every file checked, `ROCKBOX_DIR` | **Adopted** | Run from the theme's root folder, not from inside `.rockbox`. The `apps/` halves have nothing to port. |
| 2026-10-07 | `dec97ea3ba` `b662506587` | recording: skinnable recording screen | **N/A** | Neither player records. |
| 2026-10-15 | `65f8b63344` | debug: boot-data printf types | **N/A** | `HAVE_BOOTDATA` is not defined here. |
| 2026-10-16 | `b9aaec19a9` `ac3404ba36` | configure: no Android MIPS/x86; toolchains on aarch64 | **Adopted** | |
| 2026-10-15 | `04b76b253c` `32c4833822` `44c4f86d96` `cd8f5e8fd3` `4792e54cb2` `2bb2944aae` `bffcfbac33` `a4eb62e540` `955883e3ab` `fc3db7a1f4` `2a846650b0` `dd3d7b8aa3` `5221341740` `f83df128d0` `8f7f7768e5` `8d5b600068` `fbd69aa986` `a7c11ccc78` `b30d9fbb70` `3ec22c9ee9` `d8389d10b1` `79dea5d24d` `23c06e0e91` | Sony PSP, Agptek Rocker, YP-CP3, rk27xx ZSP500, x1000, sonynwz, imx31, hwstub | **N/A** | Other targets. |
| 2026-10-15 | `798ba1064e` `879107bf40` `6f36ae4e0c` `472d4c39ab` `f6b01efdd3` | plugins | **N/A** | No plugin system. |
| 2026-10-17 | `f8161c9884` | Korean translation | **N/A** | Translation. |
| 2026-10-14 | `54c1c07992` | Shrink the codec buffer from 1 MB to 512 KB | **Declined** | Both players keep 1 MiB: at 512 KiB the 6G's AAC codec has about 128 KB of heap, and libm4a's index of a long audiobook about a fifth as many chunks. |
| 2026-10-24 | `a7871a0d81` | codecs: `-O2` baseline for all codecs | **Adopted** | With the baseline moved above the library includes, or `libopus.make` snapshots `CODECFLAGS` without it and Opus builds at `-Os`. FLAC, Vorbis and AAC keep `-O2`; ALAC and libmad go to `-O3`, codeclib to `-O2`. Every codec fits the 5G's IRAM as before. |
| 2026-10-22 | `51fdc7f856` | usb_storage: fail writes with an unexpected transfer length | **Adopted** | The `usb.log` entry for a short transfer stays. |
| 2026-10-22 | `72d1473497` | usb-designware: reject transfers on unconfigured endpoints | **Adopted** | The 6G. The iAP2 and serial iAP callers already handle a failed send; the sound card ignores it. |
| 2026-10-24 | `51ea28ffd2` | Remove the hosted fiiom3klinux target | **Adopted** | The `apps/` half has nothing to port. |
| 2026-10-23 | `2facabaf93` | settings: 'show icons' is a theme setting | **Adopted (independently)** | |
| 2026-10-16 | `41b30aed48` `bd56a5f5d8` | pictureflow: embedded album art, and its manual entry | **Adopted (independently)** | The carousel takes embedded art through `art_cache.c`. |
| 2026-10-17 | `8e77162da9` `b883250b3a` | plugin API `settings_apply()`, test_boost | **N/A** | No plugin system. |
| 2026-10-19 | `0c071d5150` `4b1a197304` `bc10e4453f` `a933f290d6` `7ab156b3b2` | translation updates | **N/A** | Translation. |
| 2026-10-17 | `685eb7a1af` `c8940732da` `c715b6f7a3` `cee3cb8963` `bad21c5f52` | cabbiev2: recording, FM and remote screens, one backdrop per size | **N/A** | `wps/`. Its two new `fonts/0[56]-Cabbie-Bold.bdf` are converted into every zip by `buildzip.pl`. |
| 2026-10-20 | `3f9b8fc997` `e3b1d0c2f5` `4584b4ef02` `92ff5b292f` `299f69f56b` `c97aa2e641` `96e37a26a4` `5ba7999490` | hwstub, beastpatcher, rbutil, skinshots | **N/A** | `utils/`. |
| 2026-10-22 | `8ea6f00d6f` `4b2d55842f` `6a0cbd8212` `96fa1f9a94` `6982a638e4` `6d2b2b7bc5` `64f1b245eb` `9c5ec176d9` `aad17bb83e` `f7d31808ff` `ac867479d9` `6d8094b2a5` `7be0ce3655` `1eecf5f62f` `e0d723fdfb` `25b755a21c` `8054a1dcd0` `0098ba6023` `9377ad18c7` | imx31, Fuze v2, iPod Nano 3G, rk27xx, YP-CP3, Ingenic, AXP PMU, HM-60x | **N/A** | Other targets. |
| 2026-10-26 | `bb370f9504` `c2ade1451f` `f85b43398e` | mp4, id3: chapters as an embedded cuesheet | **Adopted (in part)** | The metadata half, but not for Nero lists: `mp4.c`'s `chpl` case is ours. `look_for_cuesheet_file()` ignores the chapter encodings, so `chapters.c` keeps reading every chapter format; upstream's chapter readers are linked and never called. |
| 2026-10-31 | `bda08c8671` | mp4: trim only an encoder-delay-sized first chapter | **Adopted** | The under-a-second test, in our bounds-checked `chpl` case. |
| 2026-10-22 | `decc6181c3` | playback: preserve USB disconnect while stopping playback | **Adopted** | |
| 2026-10-26 | `ba96040021` | codec_thread: read_filebuf of 0 bytes reads nothing | **Adopted** | |
| 2026-10-27 | `dacd53c781` | diskinfo: repaint only when requested | **Adopted (in part)** | The ATA screen; the other has no home here. |
| 2026-10-27 | `963444a591` | pictureflow: don't flush the slide cache after walking all of it | **Adopted** | In the carousel's seek macros. |
| 2026-10-31 | `790d282746` | tagtree, pictureflow: handle a refused database search | **Adopted (in part)** | The `<Random>` row and insert-all in `browser_db.c`. Cover Flow builds from `db_summary`, whose searches are checked. |
| 2026-10-26 | `73f4f069b5` `58583e3467` `2203d38f38` `4a66a0ac85` | pictureflow: slide cache edge, last album, artist line, texture column | **Adopted (independently)** | |
| 2026-10-26 | `4a821b37f3` `4fb20b03d4` `6256979302` | pictureflow: title flash, zoom 0, error strings | **N/A** | The carousel has no crossfade, configuration file or those strings. |
| 2026-10-31 | `9b1f1e9e65` `8a1aee5c76` `91e1b24441` `3716177b5d` `11c4f68656` `ab8859915b` `b486769b23` `204c49b796` `86a3bb0678` `cc41dd21c1` | playlist, tagcache, settings, debug_menu | **Adopted (independently)** | Ported from PodBox. |
| 2026-10-31 | `9836fc8c16` | bookmark: no track field is invalid | **N/A** | No bookmarks. Ported from PodBox. |
| 2026-10-26 | `5d33e09f7c` | action: don't eat scroll wheel events on a context change | **Adopted (independently)** | RockPod's form of it. |
| 2026-10-14 | `ae83f59f23` | FS#14030: reset theme settings that aren't set | **Adopted (independently)** | `F_THEME_RESET_MASK`. |
| 2026-11-02 | `2c427b055a` `65a5b08e0d` | LANG_WPS becomes LANG_WHILE_PLAYING; German translation | **Declined** | `LANG_WPS` is this fork's "Now Playing Screen". |
| 2026-11-09 | `2ae4d6cb42` `47379b4475` `f25395e6e5` | playlist: size limits from RAM | **Declined** | Both players are built as 64 MB, which would raise the ceiling to 250000; the 2000 and 10000 defaults and the 32000 ceiling stay. |
| 2026-10-28 | `32a2076078` | ROLO with custom Rockbox directories | **Adopted** | The firmware half; `BOOTDIR` is still `/.rockbox`. |
| 2026-10-30 | `0669b96d5c` `2ed4d36c17` | `HAVE_DBG_PORTS` | **Adopted (in part)** | The firmware half. The debug menu has no I/O ports screen. |
| 2026-10-26 | `4db426cca6` `d52bc0f2d7` `11156e99a9` `127dff1016` `de3dab73b7` `51e9934dcb` `b174c74001` `d9dd1f8d9d` `1bc3fe0434` | serial iap: thread at boot, Restore on Exit, RX move, sound check off, provisional authentication, shutdown notice, button release, date/time, get_u32 | **Adopted** | Restore on Exit on serial only: libiap's SetShuffle and SetRepeat still save. |
| 2026-10-26 | `c6d3012d7b` | iap: load the saved playlist when an accessory browses after cold start | **Declined** | A dock browses the database here, which an empty playlist does not empty. |
| 2026-10-26 | `baa2b4564b` | iap: fail SetCurrentPlayingTrack while stopped | **Declined** | `iap_skip_to()` starts playback instead. |
| 2026-10-26 | `6a2f2c77ad` | iap: pause when the interface mode changes | **Adopted (in part)** | Leaving Extended mode pauses; entering it does not. |
| 2026-10-26 | the other `iap:` commits on `apps/iap/` | serial iap fixes | **Adopted (independently)** | From the same RockPod work this fork took; lingo 7 ones are **N/A** (no tuner). |
| 2026-10-26 | `98b37ff36f` `8d431b8d0d` `8a675862ac` `e9ed290550` `b587cfb5e9` `c9bc89e350` `1dee7a7b36` | usb iap: re-identify, report ID 0x0F, BadParameter, random challenge, PlayControl, AuthMask, send_busy | **Adopted** | Merged with our libiap: DeferAuth still authenticates, a failed report drops its frame, and the 1.0 challenge is random too. |
| 2026-10-26 | `a13aaaf5f1` `a858040976` `19c6915d8f` | iap: 6G undock reset, PP divisor window, autobaud per UART | **Adopted** | The first two were this fork's (from RockPod). |
| 2026-10-26 | `af0205c478` | usb_core: no re-arm after a failed batch transfer | **Adopted** | The 6G's iAP audio stream ends on a failed transfer until the next start. |
| 2026-10-31 | `13a0ac9a81` `bfea54e083` `1f5236c711` | usb_storage LUN and range, stall an out-of-range write; usb-drv-arc prime wait | **Adopted** | Ported from PodBox, and taken back as upstream's. |
| 2026-10-26 | `94313491ab` `7fc6775be5` | ipod6g: no power cut before the flush; ATA flush on USB eject and ROLO | **Adopted** | Into our per-mode `ata_sleepnow()`. A USB eject now waits for the flush, up to about 6 s on the 6G. |
| 2026-10-31 | `1c0d1f5cff` `5b67f8a57a` `35f08f7eb7` `15d73677bc` `0958cb732d` `9610042dc2` `9cc5a3589d` `1854a5b053` `358d6a1f61` `8aa98b33b6` | alac, libm4a, libopus, dsd, sdl | **Adopted** | Ported from PodBox. `libalac/alac.c` stays ours, which has all five. `codecs.make` is upstream's again: `libopus.make` now takes the `-O2` itself. |
| 2026-10-27 | `df88df55f1` | voice: Piper 1.x | **Adopted** | `build-voices.sh` passes `-m` and puts the piper-tts Python first on PATH. |
| 2026-10-26 | `a0338697fb` `1e24bb882e` `4effa76914` `1414d47cd6` `bae8e18e1a` `0137ea5889` `437737913f` `46c888e5c3` | FAT FsInfo, GPT, s5l87xx bootloader multiplier, LCD shutdown, PCM started, clickwheel recovery, `RC_MENU` | **Adopted** | `46c888e5c3` was ours. |
| 2026-10-26 | the libfaad SBR and PS, wavpack, flac, metadata and utf8proc commits | codecs and metadata | **Adopted** | |
| 2026-09-09 | `2476968a20` `3b226dd23e`, and the nano 4G, S5L8720, 3DS and x1600 commits | other targets | **N/A** | |
| 2026-10-27 | `b9002ac186` `f3ffe789ef` `8e4a103eb0` | mikmod, plugin splash, radio | **N/A** | |
| 2026-10-29 | `d4c0eeb956` `35fe08dfb9` `5bc75fa315` `782dff7c87` `654e69f22d` `08c892267a` `e56ef48f7c` | serial iap: stop and seek-stop notifications, track -1, Previous restarts, colour formats, file name as title, no stale track info, SetiPodStateInfo play and seek | **Adopted** | Adapted to our iap code. |
| 2026-10-29 | `4d89096045` `943a5af196` `68e0953167` `eeedeca4bf` `d5df66a7ca` | serial iap: shared SelectDBRecord, length checks, no pause from the play status, simple remote buttons | **Adopted (independently)** | `d5df66a7ca` was ours. |
| 2026-10-30 | `f96282992b` | iap: lockup when the accessory selects a playlist | **Adopted (independently)** | `iap-library.c` loads it on the iAP thread without the UI's prompts. A "pending" reply goes first while a selection loads or the library builds (`b53b92d0f6`). |
| 2026-11-17 | `5283b204fa` | `MS_TO_TICKS` in `tick.h` | **Adopted** | `iap-core.c`'s copy removed. |
| 2026-08-23 | `6b6642fcbe` `162241602a` `3be791bc1d` `473b827ea1` | jpeg_load: Huffman counts, truncated Ogg picture, short segment, zero sampling factor | **Adopted** | The first two were ours; `3be791bc1d` ported. |
| 2026-10-31 | `619144481a` `cb36cae2bc` | id3 unsynchronised picture start; FLAC prefers a JPEG front cover | **Adopted (in part)** | Ours for id3. FLAC and Vorbis comments rank JPEG and PNG alike, both being decodable here, then a front cover. |
| 2026-10-31 | `7b7a2dde98` `a9319e71c4` | libffmpegFLAC hardening; FLAC resyncs after a bad frame | **Adopted** | Beside our own hardening. |
| 2026-11-14 | `43704e0670` `d65530a075` | alac: Rice bit cache; ARM predictor, orders 4 to 8 | **Adopted (in part)** | Upstream's predictor with our Rice decoder and 24-bit merge, each the faster on the 5G. |
| 2026-10-21 | `d93afb29bf` | libfaad: stop clearing the element every frame | **Declined** | Stale `sfb_cb` reaches `pns_decode()` on a pair with separate windows. Our partial clear stays; its `ms_used` clear and `max_sfb` check are taken. |
| 2026-11-08 | `a332000a74` | database: ignore hidden and trash folders | **Adopted** | Recycle bins at the top of a search root only. |
| 2026-10-26 | `3dc105a54a` | list: restore the foreground after the separator | **Adopted (independently)** | |
| 2026-11-19 | `6cc73ed194` | config: no dircache or RAM tagcache for CHECKWPS | **Declined** | Our CheckWPS compiles our settings list, which needs them. |
| 2026-10-03 | `f17046eee1` `33a9e98e78` `dec7062f88` | S5L87xx early boot and bounded waits, PCM queued before start, timer divider | **Adopted** | The shared S5L8702 code the 6G builds. The bootloader's PLL2 check now needs the divisor-mode lock bit. |
| 2026-11-17 | `5c5a53d90f` `62dc719762` `8f59462873` | 6G H.264 POC type 2, file open error, vuprintf `%n` | **Adopted** | |
| 2026-11-01 | `0e450f00b0` | tagtree: `%hide_special` | **Postponed** | About 20 lines in `browser_db.c`, beside our settings for the special rows. |
| 2026-11-01 | `51cd988e61` `c4fdfae7a5` `01bcba89b7` `683b5fa76b` `c1a706228c` `ec11d6ba77` `230b3624aa` | tagnavi_edit, EQ Optimizer | **N/A** | No plugin system. |
| 2026-11-16 | `a958507036` `15207b1fa4` | pcmbuf and recording buffers for 4 MiB targets | **N/A** | |
| 2026-11-08 | the nano 4G, S5L8720, erosqnative, x1000, ATJ2137, PSP, agptek, nand-ingenic, cabbiev2, rbutil, manual and `$Id` commits | other targets | **N/A** | |
| 2026-11-26 | `7c05f36b9f` `58fc3a45f4` | ipod6g: ATA transfer start and end timeouts to 2 s | **Adopted** | A slow disk or flash adapter was given up on mid-transfer. |
| 2026-11-17 | `1f9487aa15` | usb_storage: report a write cache, handle SYNCHRONIZE CACHE | **Adopted** | Both players: `HAVE_STORAGE_FLUSH` is on for ATA, so the host's flush reaches `ata_flush()`. |
| 2026-11-27 | `be8d9fe1cd` | pcm_mixer: restart PCM if a channel starts as it idles out | **Adopted** | Beside our amplitude ramp. |
| 2026-11-27 | `f3999061ff` `b433cd0d5e` | playback: end seek mode when a seek waits for the load; no second codec handle | **Adopted** | |
| 2026-11-26 | `8cab900fbe` | skin_engine: clear the `%pb` image's dither and 9-segment flags | **Adopted** | |
| 2026-11-07 | `5ab1daaa1c` `a09648f7b4` `441a356d52` | Shortcuts: unsupported files as browse shortcuts; speak the Name | **Adopted** | Files were already `SHORTCUT_FILE` here. The Name is spoken with `talk_name()`, so the Built-in voice says it. |
| 2026-11-26 | `0552824552` `92dddfa2b1` `936c75e2c7` `e97a3689c1` `0584374857` `cd32f77841` `6fc65b2d6a` `9a16664ec2` | FAT without an RTC, partition table cleared before a mount, multiboot volume root, `HAVE_RTC_IRQ` moved | **Adopted** | Merged as they are; none changes these players' behaviour. |
| 2026-11-24 | `0259c369c2` | FusionPixel 8/10/12 px fonts | **N/A** | `make zip` ships no `fonts/`. The Arcade's text font is its own build from Fusion Pixel. |
| 2026-11-12 | `3bd1bf52f5` | talk: use .talk clips by default | **Declined** | Both stay off. |
| 2026-11-22 | `61d784e3de` `11b58b5f74` `2cd9df1d7d` | translation updates | **N/A** | Translation. |
| 2026-11-18 | the PSP, YP-P2, nano 4G, erosqnative, Sansa utf8proc, Creative ZEN and manual commits | other targets | **N/A** | |

| 2026-11-29 | `ec31d1cf1a` `effd6cedf6` `a10b1fa058` | playback: the new track's id3 found under `id3_mutex`; id3 pinned while a track finishes loading; a resumed load keeps its cuesheet | **Adopted** | Ported to `apps-ipod/audio/playback.c`. |
| 2026-11-26 | `1c1bd84975` | playback: drop unused folder art when rebuffering | **Adopted** | Ported. Art still waiting for its fill, or used by the current track in any slot, is kept. |
| 2026-11-28 | `0fa78a6a33` `5a4f73e898` `e9d0a21605` | cuesheet with no tracks; the last track's index and title; `last_shuffled_start` inside the playlist | **Adopted** | Ported. |
| 2026-10-11 | `c9cdedfb93` `0b341c70c6` | skin_engine: conditionals draw on a full refresh; a clear takes the whole album art box | **Adopted** | Ported. A clear covers the `%Cd` window's part of the box, and a `%Cl` reflection with its cover. |
| 2026-10-27 | `a80beb9fa1` | cuesheet strings in a shared pool | **Adopted (independently)** | `cue_text()` here. |
| 2026-11-29 | `fc967dd718` | mp4: stop reading a chapter track once the cuesheet is full | **Adopted (in part)** | The `lib/` half; our chapters are read by `apps-ipod/metadata/chapters.c`, which does not call it. |
| 2026-11-29 | `bd3aa6088d` | storage: probe order in `CONFIG_STORAGE`, `CONFIG_STORAGE_HAS()` | **Adopted** | Our `CONFIG_STORAGE &` tests converted, in `apps-ipod/`, the bootloader and `storage_ata-6g.c`. |
| 2026-10-31 | `dd228a7b70` `235ecc8821` `07174f64f6` `013d71d396` `1292dae515` `3b1f381c75` | flac: buffers sized by the stream, 7.1, 32-bit, stepped wide LPC, ARM Rice for large parameters, seek to the end | **Adopted** | `013d71d396` is our `3af00accfd`. Our refusal of streams over 24 bits goes, as they now decode. |
| 2026-11-27 | `cb8d42cf9c` `8bfca3e7ff` `8b82fa33fd` | dircache name scan bounds; libm4a short atoms; s5l87xx clock gates with interrupts off | **Adopted** | |
| 2026-11-24 | `4396ab00cf` `9ff11fe357` | hardware video decoder API; S5L8702 LCD double buffer, rotation, video interface | **Adopted** | The 6G keeps one LCD buffer, and our interrupt-safe lock. The 6G's VPU is still built with nothing in `apps-ipod/` to call it. |
| 2026-11-29 | `6fc1ecb214` `b9e38f18c1` `3f9d104b26` `224877c7f3` | checkwps: endianness, bundled fonts checked, `-Wall -Wundef` | **Adopted** | `settings_list.c` warnings are upstream's own. |
| 2026-11-28 | `38f2d4c58a` `78ad6d5630` | translation updates | **N/A** | Translation. |
| 2026-11-29 | the nano 4G video, h264_player, mikmod, oscilloscope, Creative ZEN and plugin build commits | other targets and plugins | **N/A** | |

| 2026-10-14 | `c144658df1` | dsp: better noise shaping for dithered output | **Adopted** | Ported into our `dither.c` and `dither_arm.S`, bit-exact with upstream's C. The 4-tap filter for 88.2 kHz and up is C only. |
| 2026-12-03 | `f6e8606c6f` | fat: one bounce buffer for all drives | **Adopted** | Replaces our per-volume buffers and mutexes; its per-chunk lock does their job. |
| 2026-11-29 | `71217245e2` `ccb7788e8a` | build: compiler-written header dependencies, also for `.lds` files | **Adopted** | `apps-ipod/` makefiles ported: bitmap headers from every bitmap, `GENERATED_HEADERS` for lang and `credits.raw`. An old build directory needs one `make clean`. |
| 2026-12-10 | `1924c821fc` `81703b36b2` `01bf657b21` `cd0fa0a571` `82361230bd` `d218fa335e` | usb: hosts that cancel requests, designware NAK wait, unsigned bits, invalid transfers, endpoint state under the mask; usb_audio keeps receiving | **Adopted** | `usb_storage.c` takes `data_stage_fits()`; our `answer_no_blocks()` goes, as `send_csw()` now halts the pipe. `usb_audio.c` already re-armed first. |
| 2026-12-02 | `3d0718b654` `47c4cab676` `798bf566c3` `8d1b8b60d2` `a5bbc6b8b3` `ee41029f25` `86cf337525` `b87ccb5e52` `b260e00873` | usb iap: empty PCM buffers, safe metadata copies, release dates, batch deinit, endpoint size, sink lock, track index check | **Adopted (in part)** | Ours already had the sink lock, the stop and cursor resets, the metadata copy and the index check. Taken: the empty-buffer test, batch deinit on failure, a 192-byte endpoint, the NULL current track. |
| 2026-12-02 | `d682ec62c8` | usb iap: notify accessories on automatic track changes | **Declined** | `iap_on_track_playback_index()` notifies on the playback event; polling as well would announce each change twice. |
| 2026-12-12 | `099270c46e` | iap: extended artwork count and times | **Adopted (independently)** | Ours answers no count for a track without art, and its own times. |
| 2026-12-12 | `e9203bf456` | iap: libiap maintained in the Rockbox tree | **Adopted** | |
| 2026-12-12 | `18d21274e4` | playback: no scratch memory after the audio buffer is freed | **Adopted** | Ported to the three places `apps-ipod/audio/playback.c` frees it. |
| 2026-12-08 | `b9a245af69` | language: a short or failed read | **Adopted** | Ported. |
| 2026-10-31 | `f3f2ed30ae` `8a349d25f9` `21422ef3de` `c13b530a19` | tagcache: update rework, ramcache unloads | **Adopted (in part)** | `retrieve()` refuses a deleted entry. Our update and the tombstone check in the RAM load are our own. |
| 2026-11-29 | `640f74aab9` | skin_engine: compare `data->tree` against `INVALID_OFFSET` | **Adopted** | |
| 2026-09-29 | `a7b0b2624c` `279ac07a95` `948d3968a6` `c377aec248` `1ed9b7d145` | jpeg_load: progressive JPEGs; buffering: art handles to half the buffer | **Adopted (independently)** | Our decoder already decodes progressive art. The half-buffer cap matters only for buffers of a few hundred KB. |
| 2026-12-11 | `abb5a98c3a` | bmp: reject corrupt dimensions | **Adopted (independently)** | `read_bmp_fd()` already bounds the size and area. |
| 2026-10-27 | `04ec30afe6` | cuesheet: always on, setting removed | **Declined** | Cuesheet Support stays a setting. |
| 2026-12-07 | `cbbf3c0fc6` | debug menu: Shutdown | **Declined** | |
| 2026-11-06 | `0d612c575c` `1959263c18` | ipod: bootloaders detect an HFS-formatted iPod | **Adopted** | Bootloader only. |
| 2026-12-10 | `2aaab26aab` `4e9eabb14e` `2875060520` `a2e644e251` | checkwps: settings, list viewports, font reads, `-g -Og` | **Adopted (in part)** | The `tools/` half; our `skin_parser.c` keeps its own checkwps paths. |
| 2026-11-10 | `37fb0d5ddf` `d927d992ac` `2afe15736d` `66a4f649e5` `79b38916fc` | FLAC 6.1 downmix; unbuilt sources, s3c6400x USB and stubs removed; sdmmc card info | **Adopted** | |
| 2026-12-12 | `0422f6aa7f` `0312b9c2ca` `654839af2b` `3880ca98a3` `a479eb8a62` | `elf.h` from assembly, `PF_NOINIT`, no utf8proc at 4 MB, a voice correction, `rockboxdev.sh` exit status | **Adopted** | |
| 2026-12-09 | `8af13d76d5` | WPS context menu without `HAVE_ALBUMART` | **N/A** | All our players have album art. |
| 2026-12-04 | `1eb750291f` `3e617ac53f` `56a1447e94` `f99e13430b` `7ae640414d` | translation updates | **N/A** | Translation. |
| 2026-12-10 | the iriver E150, Creative ZEN Vision:M, RBVP, nano 4G, h264_player, lua, PSP, rk27xx, s3c2440, xDuoo X3, echoplayer, Agptek Rocker and viewers.config commits | other targets and plugins | **N/A** | |

| 2026-12-13 | `49971bb53d` `62590e45b6` `162293e8c9` `3034c19d70` `85e82b8f3f` | kernel: `thread_stack_left()`; skin parser: first nested error in PC builds, a stack reserve, else-if chains without recursing, 16 levels at most | **Adopted** | The simulator's warning of a skin nested too deep is ported to our `skin_data_load()`. The deepest shipped skin nests 5 levels. |
| 2026-12-13 | `f92fce5e33` `3cd3ed929d` `e4258f4c34` | skin engine: no drawing past the stack reserve, else-if chains drawn without recursing, parse depth on the debug screen | **Adopted** | Ported. Our `%sf`, `%pd`, `%trm` and `%wr`, which nest through their arguments like `%if()`, check the same reserve. |
| 2026-10-26 | `a9feb003a0` | skin_engine: reset the UI viewport when its `%VI` becomes hidden | **Adopted** | Replaces RockPod's unconditional reset: only the label the hidden `%VI` selects is reset. |
| 2026-12-10 | `2f748e655b` | usb_storage: check every data stage against the CBW | **Adopted** | Our command history and transfer log stay beside the new `out_data` resets; the buffers are still never freed on disconnect. |
| 2026-12-10 | `3cdb800efe` | usb-designware: `usb_drv_reset_endpoint()` | **Adopted** | Identical to ours, which goes. It also turns on `USB_HAS_RESET_ENDPOINT` for the 6G. |
| 2026-11-19 | `b4fdf0c0b5` `10f45520db` | fat: read-ahead through the disk cache pool, on by default | **Adopted** | On for all three players: 6 KB of RAM on the 5G and 4G, 48 KB on the 6G, where it works only with 4 KB logical sectors. A failed read-ahead is reported by `fat_report()`. |
| 2026-12-13 | `05ec1fcc33` | tagcache: skip deleted tags in a direct disk search | **Adopted** | Ported. |
| 2026-12-16 | `f4ee5f54fe` | shortcuts: trailing slash for Browse shortcuts | **Adopted** | Ported into our guarded `set_shortcut_path()`. |
| 2026-10-31 | `f1b7739e38` | iap: chapter, play and pause PlayControl codes | **Adopted (in part)** | Play and Pause. The chapter codes were ours. |
| 2026-10-31 | `0572ef8ed6` `a3a2aa84d9` | iap: browse the database; report chapters | **Adopted (independently)** | `iap-library.c` and `iap-chapters.c`. |
| 2026-10-31 | `df95338515` | buflib: the block header in `buflib_allocatable()` | **Adopted (independently)** | Ours, taken upstream. |
| 2026-12-01 | `602475c9cb` | tagcache: unused declaration | **Adopted (independently)** | |
| 2026-11-28 | `06df23e806` | tagcache: one `ready_state` for the "ready" flags | **Declined** | Our boot wait, root menu and Update read the three flags. |
| 2026-11-28 | `2c9162428f` `89965bdd1f` | db init and update in the foreground | **Declined** | Update and Rebuild are background tasks here; blocking would freeze the player after each USB eject. |
| 2026-12-16 | `4ddc448a1a` `e1fa4ccb17` | mask_select with Save and Cancel; File, Browse and Playlist Menu shortcut names | **Declined** | |
| 2026-12-13 | `6e07ad2e55` `f805d964d8` `511bd0a2bf` `acbe8957e3` `9f0d6e19bc` `01ffbbc0bc` | bootloaders: no `root_realpath`, no `fat_time()`, USB thread priority, sdmmc LED, Sansa centring | **Adopted** | None touches the iPod bootloaders' own files. |
| 2026-12-16 | `564e04dd5f` `ba7a55aa15` | translation updates | **N/A** | Translation. |
| 2026-12-16 | the h264_player, SDL plugins, sdmmc_host, iriver E150, rk27xx, as3525v2, RBVP, mkinfo, nano 4G, jz47xx, stm32, Creative ZEN, isp1583, Android, cRSID and manual commits | other targets and plugins | **N/A** | |

| 2026-12-20 | `93226104e2` `66a8d633ce` `28b2a2f4d2` `55ab13a20d` | mpa: a whole-frame start skip, zeroed guard bytes, 576-sample MPEG-2/2.5 frames, `sbsample_prev` in IRAM on the PP5020 | **Adopted (in part)** | The skip fix was ours, from RockWheel. Our decode thread on the COP has no `sbsample_prev`, and `stream_buffer` stays in IRAM, where the COP reads the guarded tail by its own address. |
| 2026-12-24 | `4fd76c75f3` | fat: seek a FAT sector at a time | **Adopted (independently)** | Ours also keeps seek marks. |
| 2026-12-24 | `bd6a06586f` | unicode: plain ASCII is not normalised | **Adopted (independently)** | Our `nfc.c` returns after one pass for a string with nothing to compose. |
| 2026-12-19 | `83527df11d` | powermgmt: custom battery curves copied whole | **Adopted** | The same fix as ours, which goes. |
| 2026-12-19 | `3e7f766d03` | ipod6g ATA: CE-ATA timeout and return type, no deadlock on a failed reset | **Adopted** | The mutex fixes were ours; a CE-ATA command's failure now reaches the retry and reset path. |
| 2026-12-14 | `c0329b90b5` | s5l8702: `INIT_ATTR` code in the codec buffer | **Adopted** | 70 KB of RAM back on the 6G. |
| 2026-12-24 | `cd7a6c107f` `42275e6b98` | metadata: Vorbis comments through a buffer; file: names found in dircache in place | **Adopted** | Our 501-byte value buffer stays. |
| 2026-12-22 | `5dac005fc1` `9448ef8d12` | tlsf: the first area inside the pool; a new pool every time | **Adopted** | |
| 2026-10-21 | `44173f7d9a` `bec5991919` `fe80f6b7ae` `ef11fab463` | libfaad: ARMv4 multiply order, PS buffers, SBR window in assembly | **Adopted** | |
| 2026-12-23 | `e5df7d49a4` `e1b1af4e27` | erosqnative: hw1-3 blue light; 20 ms after display on | **Adopted** | The H2. |
| 2026-12-23 | `591be24631` `3911cef8da` `26d1c2a6bc` `8d61df1bdd` `7ace738be6` `44a822e592` | voice: Piper 1.9, started when needed, `PIPER_HTTP_PORT` | **Adopted** | `build-voices.sh` asks for 1.9; our paths in `voice.pl` stay. |
| 2026-12-26 | `421bbfe321` `6b021a4d6c` `21996a99bf` `f2e916feb2` | BSD strtol; Clang syntax and naked trampolines; IRAM declarations | **Adopted** | Our `panicf()` stores SP through memory, in the assembly-only form. |
| 2026-12-14 | `406411b1e4` `fca9fbb4c5` `f5694dd630` `d277ba5d7b` | tagcache: buffer size checked first, the RAM load's fd, duplicates through a hash table, unused tags checked a batch at a time | **Adopted** | Ported. Our RAM unload never frees the buffer, so the load race is not here. The batch is flushed by every pass that deletes and before every merge, and blanks the RAM copy too. |
| 2026-12-23 | `8d107fbde4` `5f8a7d10e5` | tagcache: new ids at the list head; no commit for an empty update | **Adopted (independently)** | |
| 2026-12-23 | `2b364410d7` `a6f05c2f44` | tagcache: Quick load to RAM; filename CRCs while scanning | **N/A** | Our path index does both jobs. |
| 2026-12-27 | `14f97d8f35` `fccba592af` | settings: no callback for an unchanged on/off value from a .cfg | **Adopted** | Ported. |
| 2026-12-20 | `eb6dc4286f` | shortcuts: the audio icon | **Adopted** | Ported. |
| 2026-12-23 | `ee65e6a114` | Romanian and Moldovan translations | **Adopted (in part)** | The phrases whose English is upstream's. |
| 2026-12-20 | `88a8669cbd` `802843aaaa` `a0dfa1a97e` | `%px` overflow; `%strip` on special entries; battery time unknown | **Adopted (independently)** | |
| 2026-12-25 | `8cf4fa12aa` | list: a row at least as high as its icon | **Declined** | A row is its font's height; themes lay out art rows by it. |
| 2026-12-20 | `79d880ee43` `a9472d3a46` `5aa8510e8f` `e4ec3cf1da` | icon: `NOICON` and `ICON` removed; shortcuts tidied | **Declined** | Clean-ups; nothing merged depends on them. |
| 2026-12-22 | `02b4172236` `a1cae5cae2` `176f2d273a` `51bc5a915a` | pictureflow progress bar, text viewer, `<HOME>` playlists, Italian | **N/A** | No such code or string here. |
| 2026-12-28 | the nano 4G FTL, iriver E150, Agptek Rocker, HiBy, x1000/x1600 bootloader, rbutil, builds, hosted LCD, rgnano, jz4760, atj213x, lua and manual commits | other targets and plugins | **N/A** | |

Complete through `fca9fbb4c5` (2026-12-29), merged as `89f8036339`.

---

# RockPod commit log

| RockPod path | Default |
| --- | --- |
| `apps/` | **Port by hand** into `apps-ipod/`, same filename. Usually only include paths and comments differ. |
| `apps/plugins/pictureflow/` | **Check first.** It is `screens/covers/carousel.c` here, without the track list. |
| `themes/Themify_2/` | **N/A**: this fork's copy is a rewrite. |
| `firmware/`, `lib/`, `tools/` | **N/A**: RockPod is pre-rebase there. Take from Rockbox. |

| Date | RockPod | Summary | Status | Note |
| --- | --- | --- | --- | --- |
| 2026-07-13 | `9e30268` | fix empty list on LCD wake | **Declined** | Removing `current_lists = NULL` in `widgets/list.c` crashes: the NULL is all that bounds the pointer's lifetime, and a status-bar refresh after the owning screen exits calls through reused stack. The empty list is fixed here instead by `skin_flush_dirty()` in the list's update callback. |
| 2026-07-30 | `3b6fd8d` | iap: adopt upstream's remote fixes and tighten spec conformance | **Adopted (independently)** | Its IDPS and spec conformance came with `951d17c057`, in the iap-parity merge `6ce19aab46`. |
| 2026-07-30 | `4d80394` | fix PictureFlow track list highlight using wrong text color | **N/A** | No track list. |
| 2026-07-30 | `3e29bfa` | revert PictureFlow track list to the selector text colour | **N/A** | Same. |
| 2026-07-30 | `82d6fa2` | PictureFlow: full line of spacing on the album/artist lines | **Adopted** | As part of `320c006b4f`. |
| 2026-07-30 | `5696534` | PictureFlow: widen the bottom offset only for two-line mode | **Adopted** | Same net. |
| 2026-07-30 | `8dcef26` | revert PictureFlow layout tweaks and the Themify 2 font swap | **Adopted** | Same net. |
| 2026-07-30 | `e844e56` | update Themify 2 to the latest upstream release | **Declined** | Would discard this fork's rewrite. |
| 2026-07-30 | `b8bd8d6` / `2f9e202` / `e1d9acc` | Themify 2 fonts and menu centring | **Declined** | With `e844e56`. |
| 2026-07-31 | `a64efb6` | iap: fix a 4GB memmove and a buffer-full check that inverted | **Adopted (in part)** | Taken: the `(iap_rxlen-2)` underflow in `iap_getc()`. The rest is already bounded here. |
| 2026-07-31 | `77fe839` | iap: fix a panic on long track tags and an unbounded database loop | **Adopted** | The record bound clamps the count rather than adding it to the start. |
| 2026-07-31 | `53bdc10` | iap: stop an accessory locking the device up via audio_skip() | **Adopted** | Extended to the Simple Remote track-index command in `iap-lingo3.c`, which RockPod has not fixed. |
| 2026-07-31 | `99b21cd` | iap: enlarge the thread stack | **Adopted** | 12K. At 6K the overflow corrupted packets silently. |
| 2026-07-31 | `be4fb2f` `b09947a` `ebd26f4` `e605740` `9815533` `feb1924` | iap: IDPS session state, transaction IDs, lingo version | **Adopted** | With `951d17c057`: serial iAP identifies by IDPS, with transaction IDs. |
| 2026-07-31 | `8655fb3` | Themify 2: match the PictureFlow selector to the menu highlight | **N/A** | No track list. |
| 2026-07-31 | `af38f7e` | PictureFlow: honour "selector type" instead of assuming one style | **N/A** | No track list. |
| 2026-07-31 | `2b3dbc1` `42e80a7` `82f13a0` | PictureFlow selector draw mode and mode classification | **N/A** | Follow `af38f7e`. |
| 2026-07-31 | `7fa092c` | PictureFlow: advance the flip by elapsed time, not frame count | **Adopted** | `320c006b4f`. |
| 2026-07-31 | `bf6a974` | PictureFlow: don't snap the centre slide when no time has passed | **Adopted** | With the above. |
| 2026-07-31 | `0a3446e` | PictureFlow: fix the centre-slide flash properly, and bound the advance | **Adopted** | `320c006b4f` for the bound; the flash was fixed separately in `bdb8a73e8d`. |
| 2026-08-28 | `3b6d477` | iap: overhaul accessory protocol support | **Adopted (in part)** | 154 files, taken in parts: see below. |

Complete through `3b6d477` (2026-08-28), which RockPod's rewritten history now
calls `951d17c057`. Check with `git ls-remote`, not a
local clone, which reads as "nothing new" whether or not it is.

## What was taken from `3b6d477`

The Extended Interface browsing it adds — `iap-db.c`, `iap-media.c` and the
test rig — is **Declined**: `iap-library.c` serves every transport here. Its
chapters, album art and IDPS were taken later, in the iap-parity merge
(`6ce19aab46`); `iap-sources.md` says which part came from where. The hardening
underneath was judged against this tree, since RockPod's `firmware/` and
`lib/` are pre-rebase.

| Part | Status | What |
| --- | --- | --- |
| `lib/rbcodec/metadata/mp4.c` | **Adopted (in part)** | A `chpl` box shorter than its header no longer wraps `size` into a 4 GB seek. The chapters feature is declined. |
| `database/tagcache.c`, `.h` | **Adopted (in part)** | A read error is no longer taken for "no match", so a truncated index cannot pass a short list off as the whole one. Snapshot accessors declined. |
| `usbstack/usb_storage.c` | **Adopted (independently)** | `set_transfer_range()` makes the LBA arithmetic overflow-safe for all four READ/WRITE commands, and the CBW's LUN is bounds-checked. |
| `playlist/playlist.c` | **Adopted (in part)** | `get_track_filename()` and `playlist_get_track_info()` read the indices under the lock; the control file checks `fsync()` and `lseek()`. Staged/snapshot API declined. |
| `iap/iap-core.c`, `iap-lingo*.c` | **Adopted (in part)** | `iap_getc()` drops a malformed length. Not RockPod's long-form check, though: the Onkyo DS-A3 sends its certificate in long frames below 0xFD. IDPS came later with the iap-parity merge; EI browsing is declined. |
| `s5l8702/ipod6g/storage_ata-6g.c` | **Declined** | A second implementation of the SSD sleep this fork already has. |
| `usbstack/usb_audio.c`, `usb-designware.c` | **Declined** | RockPod's USB audio source. Here USB iAP's configuration 2 is the source. |

---

## Keeping this current

Both parents need checking: a Rockbox sync says nothing about RockPod.

### Rockbox

```bash
git fetch rockbox

# New commits since the last row in the Rockbox table
git log --reverse --format='%h | %ad | %s' --date=short <last-listed>..rockbox/master

# What a commit touches -- this picks the triage rule
git show --stat --format='' <commit>

# Later commits on the same file? (cancelling pairs, dead ends)
git log --oneline <base>..rockbox/master -- <file>

# Already in the application layer? Never trust a clean merge.
grep -rn "<identifier>" apps-ipod/
```

`sh tools/upstream-apps-port.sh` lists the upstream commits to port, each
`apps/` file already mapped to its `apps-ipod/` counterpart, and marks `!!`
those whose `firmware/` or `lib/` half merges in and builds. After a merge,
pass `--since <old merge base> --to <merged commit>`.

To check that a merge changed nothing it should not, build both targets either
side of it and compare object by object. Compare objects, not sections: a few
changed bytes shift every later address. `version.o` and `panic.o` (the commit
hash) always differ, and `credits.o` when a name is added.

To list which `apps-ipod/` file each upstream `apps/` file became:

```bash
find apps-ipod \( -name '*.c' -o -name '*.h' \) -print0 | xargs -0 awk '
/was:/ && !done[FILENAME] {
  l=$0; sub(/.*was:[ \t]*/,"",l); gsub(/[ \t\r]+$/,"",l)
  if (l ~ /^apps\//) { print l "\t" FILENAME; done[FILENAME]=1 }
}'
```

### RockPod

A separate checkout, not a remote, so compare the two trees directly.

```bash
RP=../rockpod                      # wherever the RockPod checkout lives
git -C "$RP" fetch origin && git -C "$RP" log --oneline <last-listed>..origin/master

# What a commit touches, and whether this fork has the file at all
git -C "$RP" show --stat --format='' <commit>

# Divergence in one file: PodBox's copy against RockPod's
diff -u "$RP/apps/<path>" "apps-ipod/<path>"
```

Judge a commit by whether its own hunks apply, not by the size of the file
diff: include paths and comments differ throughout. And check that the feature
still exists before triaging a fix to it — if `grep` finds the identifier
nowhere in `apps-ipod/`, that is the answer.

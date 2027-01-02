#!/bin/sh
# Build the current commit on the build server and publish it as the rolling
# `latest` release, plus the Windows simulator as `Simulator`, the voice files
# as `Voices` and the bootloader installer as `Bootloader`. The themes ship
# inside the firmware zips, each player's in the versions made for its screen.
#
# There are no version tags. Every run replaces all four releases and moves
# their tags to the commit that was built, so the release page always shows the
# current build and nothing else.
#
# Four releases rather than one page of assets: the firmware zips unpack onto
# a player, the simulator zips unpack onto a PC, the voice zips are optional
# extras and the bootloader is installed once from a PC, and a page that offers
# them all side by side invites unpacking the wrong one.
#
# Only `latest` is marked Latest. GitHub features that release and the
# repository's front page links to it, so the other three are published with
# --latest=false: what a visitor is offered first has to be the firmware.
#
# The build server is not recorded here -- see PODBOX_BUILD_SERVER below.
#
# The zips are built from a clean `git archive` of the commit being released,
# extracted into its own directory on the server -- deliberately NOT from the
# dev tree, so the zips provably match the tag rather than whatever happened to
# be lying around in it.
#
# The archive is taken with core.autocrlf/core.eol forced off. `git archive`
# otherwise honours this checkout's autocrlf=true and produces CRLF, which
# lands `#!/bin/sh^M` on the server and fails the first build with "bad
# interpreter". Forcing them off ships true blob content, which also means no
# `sed 's/\r$//'` pass is needed -- and that matters, because such a pass
# applied to a binary (the 4bpp theme font) silently eats any 0x0D that happens
# to precede a 0x0A.
#
# Nothing reaches GitHub until every target has built and every zip has been
# checked, so a failed build leaves the previous release standing.
#
# Usage: ./release.sh [options]
#
#   --server U@H  build server. Defaults to $PODBOX_BUILD_SERVER; required.
#   --root PATH   build directory on the server, relative to its home
#                 directory. Defaults to $PODBOX_BUILD_ROOT or podbox-release.
#   -y            don't ask for confirmation before publishing
#   --draft       upload each release as a draft named <release>-next and
#                 stop there: the published releases, their tags, the Tools
#                 build and the Arcade's repositories are left as they are
#   --dry-run     build and verify, then stop -- the existing releases stand.
#                 Required on any branch but master.
#   --first-release  publish although origin has no `latest` tag, listing
#                 the whole history (capped) as the changes
#   --no-sim      skip the simulator; leave the Simulator release as it is
#   --no-voices   skip the voice files; leave the Voices release as it is
#   --no-arcade   leave the Arcade's build action, game template and the
#                 two IDE pages as they are (release-arcade.sh publishes them)
#   --no-tools    leave the Tools release (the library fetch tools for
#                 Windows and macOS) as it is
#   --no-installer  leave the Installer release (the PodBox Installer for
#                 Windows, macOS and Linux) as it is
#
# The PodBox Installer reads each release from build-info, which this script
# writes and release-arcade.sh publishes on gh-pages as installer/, beside
# the release notes it shows before an update. Under --no-arcade it is not
# published, and installers keep offering the previous release.
#
# Requires: ssh to the build server (key-based, non-interactive), and `gh`
# installed and authenticated THERE -- see the --repo note further down, and
# mingw-w64 for the bootloader installer's tools. The simulator also needs the
# SDL2 mingw wrapper on the server; --no-sim is the way past a box without it.
# The voices need Piper there (see build-voices.sh); --no-voices is the way
# past a box without it. A first voice run takes about an hour.

set -eu

# The build server is deliberately not baked in: this script is committed to a
# public repo and the box is someone's private machine. Supply it per-user via
# the environment (export PODBOX_BUILD_SERVER=user@host in your shell profile)
# or per-run with --server.
SERVER=${PODBOX_BUILD_SERVER:-}

# Kept relative so it resolves against the remote account's home directory and
# no username is written down here either.
REMOTE_ROOT=${PODBOX_BUILD_ROOT:-podbox-release}

TARGETS="ipod6g ipodvideo ipod4g ipodcolor ipodmini1g erosqnative"

# The four releases, reused forever. Their tags are moved to each commit built.
RELEASE=latest
SIM_RELEASE=Simulator
VOICES_RELEASE=Voices
BOOT_RELEASE=Bootloader

# What build-bootloader.sh makes, under the name it is published as, and
# the two bootloaders published beside it for the PodBox Installer.
BOOT_ASSET=podbox-bootloader.zip
BOOT_FILES="bootloader-ipod6g.ipod bootloader-ipodvideo.ipod"
BOOT_FILES_IN_ZIP="podbox-bootloader/bootloader-ipod6g.ipod podbox-bootloader/bootloader-ipodvideo.ipod"

# The player each target is, as the notes name it
player_name() {
    case "$1" in
        ipod6g)    echo "iPod Classic 6G/7G" ;;
        ipodvideo) echo "iPod Video 5G/5.5G" ;;
        ipod4g)    echo "iPod 4G (greyscale)" ;;
        ipodcolor) echo "iPod photo / iPod with colour display" ;;
        ipodmini1g) echo "iPod mini (1st generation)" ;;
        erosqnative) echo "HiFi Walker H2" ;;
    esac
}

# Published asset names. The build directory's own name means nothing to
# somebody choosing a download.
asset_name() {
    case "$1" in
        ipod6g)    echo "rockbox-ipod6g.zip" ;;
        ipodvideo) echo "rockbox-ipodvideo-5g.zip" ;;
        ipod4g)    echo "rockbox-ipod4g.zip" ;;
        ipodcolor) echo "rockbox-ipodcolor.zip" ;;
        ipodmini1g) echo "rockbox-ipodmini1g.zip" ;;
        erosqnative) echo "rockbox-h2.zip" ;;
    esac
}

# The same zip without .rockbox/tools/, for anyone whose browser, network or
# antivirus will not let a zip holding Windows executables through.
notools_asset_name() {
    case "$1" in
        ipod6g)    echo "rockbox-ipod6g-no-tools.zip" ;;
        ipodvideo) echo "rockbox-ipodvideo-5g-no-tools.zip" ;;
        ipod4g)    echo "rockbox-ipod4g-no-tools.zip" ;;
        ipodcolor) echo "rockbox-ipodcolor-no-tools.zip" ;;
        ipodmini1g) echo "rockbox-ipodmini1g-no-tools.zip" ;;
        erosqnative) echo "rockbox-h2-no-tools.zip" ;;
    esac
}

# Each build's link map rides with the release rather than in the zip, which
# is synced onto the player. A panic address resolves only against the build
# that crashed, and this is the one copy of it kept. Named to sort after the
# zips, which must be what a visitor sees first.
map_name() {
    case "$1" in
        ipod6g)    echo "symbols-ipod6g.map" ;;
        ipodvideo) echo "symbols-ipodvideo-5g.map" ;;
        ipod4g)    echo "symbols-ipod4g.map" ;;
        ipodcolor) echo "symbols-ipodcolor.map" ;;
        ipodmini1g) echo "symbols-ipodmini1g.map" ;;
        erosqnative) echo "symbols-h2.map" ;;
    esac
}

sim_asset_name() {
    case "$1" in
        ipod6g)    echo "simulator-ipod6g.zip" ;;
        ipodvideo) echo "simulator-ipodvideo-5g.zip" ;;
        ipod4g)    echo "simulator-ipod4g.zip" ;;
        ipodcolor) echo "simulator-ipodcolor.zip" ;;
        ipodmini1g) echo "simulator-ipodmini1g.zip" ;;
        erosqnative) echo "simulator-h2.zip" ;;
    esac
}

# A voice file is made for one build and will not load on another player
voices_asset_name() {
    case "$1" in
        ipod6g)    echo "voices-ipod6g.zip" ;;
        ipodvideo) echo "voices-ipodvideo-5g.zip" ;;
        ipod4g)    echo "voices-ipod4g.zip" ;;
        ipodcolor) echo "voices-ipodcolor.zip" ;;
        ipodmini1g) echo "voices-ipodmini1g.zip" ;;
        erosqnative) echo "voices-h2.zip" ;;
    esac
}

# The firmware binary in each zip
firmware_file() {
    case "$1" in
        erosqnative) echo .rockbox/rockbox.erosq ;;
        *)      echo .rockbox/rockbox.ipod ;;
    esac
}

# What bundle-font.sh and bundle-games.sh add: the Arcade's text font and
# carts. The H2 and the mini have no Arcade, and their zips none of them.
games_want() {
    case "$1" in
        erosqnative|ipodmini1g) ;;
        *)      echo .rockbox/games/font.bin .rockbox/games/spike.pbg \
                     .rockbox/games/musicquiz.pbg \
                     .rockbox/games/brickmania.pbg ;;
    esac
}

# What bundle-video.sh adds: the iPod Video's VideoCore images, H.264's and
# MPEG-4's, without which that video plays not at all there and nothing
# else says so
video_want() {
    case "$1" in
        ipodvideo) echo .rockbox/bcmvideo.bin .rockbox/bcmvideo-mp4v.bin ;;
    esac
}

# The themes bundle-theme.sh puts in each player's zip, named by files only it
# writes: a .cfg, a .sbs and, where the theme has one, a bitmap, because a
# half-copied theme still passes a .cfg-only check
theme_want() {
    case "$1" in
        ipod4g) set -- .rockbox/themes/scrim160.cfg .rockbox/wps/scrim160.sbs \
                       .rockbox/themes/iclassic160.cfg \
                       .rockbox/wps/iclassic160.sbs \
                       .rockbox/fonts/LICENSE-Galmuri.txt ;;
        ipodcolor) set -- .rockbox/themes/scrim220.cfg \
                       .rockbox/wps/scrim220.sbs \
                       .rockbox/wps/scrim220/volband.bmp \
                       .rockbox/themes/iclassic220.cfg \
                       .rockbox/wps/iclassic220.sbs \
                       .rockbox/wps/iclassic220/battery.bmp ;;
        ipodmini1g) set -- .rockbox/themes/scrim138.cfg \
                       .rockbox/wps/scrim138.sbs \
                       .rockbox/wps/scrim138/volband.bmp \
                       .rockbox/themes/iclassic138.cfg \
                       .rockbox/wps/iclassic138.sbs \
                       .rockbox/fonts/LICENSE-Galmuri.txt ;;
        *)      set -- .rockbox/themes/scrim.cfg .rockbox/wps/scrim.sbs \
                       .rockbox/wps/scrim/volband.bmp \
                       .rockbox/themes/iclassic_square.cfg \
                       .rockbox/wps/iclassic_square.sbs \
                       .rockbox/wps/iclassic_square/battery.bmp ;;
    esac
    echo "$*"
}

# The theme a simulator's simdisk starts on
sim_theme() {
    case "$1" in
        ipod4g) echo scrim160 ;;
        ipodcolor) echo scrim220 ;;
        ipodmini1g) echo scrim138 ;;
        *)      echo scrim ;;
    esac
}

# Every target's asset of one kind, for a gh upload: assets NAME_FUNCTION
assets() {
    for t in $TARGETS; do printf '%s ' "$("$1" "$t")"; done
}

cd "$(dirname "$0")"

die() { echo "release: $*" >&2; exit 1; }
say() { echo; echo "==> $*"; }

ASSUME_YES=
DRAFT=
DRY_RUN=
FIRST_RELEASE=
WITH_SIM=1
WITH_VOICES=1
WITH_ARCADE=1
WITH_TOOLS=1
WITH_INSTALLER=1

while [ $# -gt 0 ]; do
    case "$1" in
        -y|--yes)   ASSUME_YES=1 ;;
        --draft)    DRAFT=--draft ;;
        --dry-run)  DRY_RUN=1 ;;
        --first-release) FIRST_RELEASE=1 ;;
        --no-sim)   WITH_SIM= ;;
        --no-voices) WITH_VOICES= ;;
        --no-arcade) WITH_ARCADE= ;;
        --no-tools) WITH_TOOLS= ;;
        --no-installer) WITH_INSTALLER= ;;
        --server)   [ $# -ge 2 ] || die "--server needs user@host"
                    SERVER=$2; shift ;;
        --root)     [ $# -ge 2 ] || die "--root needs a path"
                    REMOTE_ROOT=$2; shift ;;
        # Print the header block, however long it grows -- a fixed line range
        # silently truncates the moment an option is added.
        -h|--help)  awk 'NR>1 { if (!/^#/) exit; sub(/^# ?/, ""); print }' "$0"
                    exit 0 ;;
        -*)         die "unknown option '$1'" ;;
        *)          die "unexpected argument '$1' -- this script takes no
       version; it always publishes the current commit as '$RELEASE'" ;;
    esac
    shift
done

# A draft run publishes nothing, so it leaves the Tools build and the
# Arcade's repositories alone too
[ -z "$DRAFT" ] || { WITH_TOOLS=; WITH_ARCADE=; WITH_INSTALLER=; }

[ -n "$SERVER" ] || die "no build server. Either
         export PODBOX_BUILD_SERVER=user@host
       in your shell profile, or pass --server user@host. It is not stored in
       the repo on purpose."

# ---------------------------------------------------------------- preflight --

say "Checking the tree"

[ -z "$(git status --porcelain)" ] ||
    die "working tree is not clean -- commit or stash first, so the zips match the tag"

# The settings and the two documents that describe them, which nothing else
# runs. A mismatch ships a setting whose Explain entry is empty or a guide
# describing a player that no longer exists -- neither of which shows up in a
# build, a zip check or on the device. Here rather than in build-hw.sh: a
# half-written feature has every right to be undocumented while it is being
# written, and a release has none.
sh tools/check-settings-docs.sh ||
    die "settings and their documents disagree -- see the lines above"

# Fetched first, so the comparison below and the notes' start point are
# against origin as it is now, not as of this checkout's last fetch.
git fetch --quiet --no-tags origin || die "can't fetch origin"

# A rehearsal tags nothing, and builds from git archive, so it needs nothing
# pushed: unpushed work can be rehearsed before it goes out.
if [ -z "$DRY_RUN" ]; then
    UPSTREAM=$(git rev-parse --abbrev-ref '@{u}' 2>/dev/null) ||
        die "this branch has no upstream; push it before releasing"
    [ "$(git rev-parse HEAD)" = "$(git rev-parse '@{u}')" ] ||
        die "HEAD differs from $UPSTREAM -- push first, so the tag names a published commit"
fi

# The release belongs to whatever origin points at here. Derived rather than
# hardcoded so a renamed fork doesn't silently publish to the wrong place.
SLUG=$(git remote get-url origin | sed -e 's#^.*github\.com[:/]##' -e 's#\.git$##')
case "$SLUG" in
    */*) ;;
    *)   die "can't work out the GitHub repo from origin ($SLUG)" ;;
esac

BRANCH=$(git rev-parse --abbrev-ref HEAD)
COMMIT=$(git rev-parse --short HEAD)

# `latest` is what every player installs, so it is published from master
# only. A feature branch can still rehearse a release with --dry-run.
[ "$BRANCH" = master ] || [ -n "$DRY_RUN" ] ||
    die "on branch $BRANCH -- releases come from master (--dry-run is allowed)"

say "Checking the build server"

ssh -o BatchMode=yes -o ConnectTimeout=10 "$SERVER" true 2>/dev/null ||
    die "can't reach $SERVER"

ssh -o BatchMode=yes "$SERVER" 'command -v arm-elf-eabi-gcc >/dev/null' ||
    die "no arm-elf-eabi-gcc on $SERVER"
ssh -o BatchMode=yes "$SERVER" 'command -v mipsel-elf-gcc >/dev/null' ||
    die "no mipsel-elf-gcc on $SERVER -- the H2 needs it (tools/rockboxdev.sh --target=i)"

# build-sim.sh checks this too, but only after configure has wiped and
# recreated the build directory -- and finding out here costs two firmware
# builds less.
ssh -o BatchMode=yes "$SERVER" 'command -v x86_64-w64-mingw32-gcc >/dev/null' ||
    die "no x86_64-w64-mingw32-gcc on $SERVER -- the bootloader installer's tools need it"
if [ -n "$WITH_SIM" ]; then
    ssh -o BatchMode=yes "$SERVER" \
        'PATH=$HOME/bin:$PATH command -v x86_64-w64-mingw32-sdl2-config >/dev/null' ||
        die "no x86_64-w64-mingw32-sdl2-config on $SERVER (\$HOME/bin holds the
       wrapper; the SDL2 mingw package it points at is not packaged and has to
       be staged). Pass --no-sim to skip the simulator."
fi

ssh -o BatchMode=yes "$SERVER" 'command -v gh >/dev/null' ||
    die "gh is not installed on $SERVER"

ssh -o BatchMode=yes "$SERVER" 'gh auth status >/dev/null 2>&1' ||
    die "gh on $SERVER is not authenticated (run: ssh $SERVER gh auth login)"

# ------------------------------------------------------------------- notes --
# Everything since the last release, which is wherever the `$RELEASE` tag
# currently points. That tag is asked of origin rather than looked up locally:
# nothing here creates it, gh does, on the server.
#
# It is also the only tag worth asking about. This tree mirrors upstream
# Rockbox, so upstream's tags (v3.x, v4.0-final) ARE ancestors of HEAD and the
# fork has none of its own in that history: `git describe` walks straight into
# upstream's changelog. `$RELEASE` always names a commit this script itself
# published, so no override for the start point is needed.

say "Working out what has changed"

REMOTE_TAG=$(git ls-remote --tags origin "refs/tags/$RELEASE" 2>/dev/null || true)

# An annotated tag lists two lines, the tag object and a `...^{}` line naming
# the commit. Prefer the dereferenced one; a lightweight tag has only the first.
PREV=$(printf '%s\n' "$REMOTE_TAG" | sed -n 's/^\([0-9a-f]\{7,\}\).*\^{}$/\1/p')
[ -n "$PREV" ] ||
    PREV=$(printf '%s\n' "$REMOTE_TAG" | sed -n 's/^\([0-9a-f]\{7,\}\).*/\1/p')

# The notes start where the last release ended, so a release that cannot be
# found, or names a commit HEAD does not contain, is refused: the first would
# list the whole history and the second publishes an older build over a newer
# one. A rehearsal only warns. --first-release lists the whole history.
if [ -n "$PREV" ] && ! git cat-file -e "$PREV^{commit}" 2>/dev/null; then
    WHY="the $RELEASE release names $PREV, which origin does not have"
elif [ -n "$PREV" ] && ! git merge-base --is-ancestor "$PREV" HEAD; then
    WHY="the $RELEASE release names $PREV, which HEAD does not contain -- this
       checkout is behind or has diverged from what was released"
elif [ -z "$PREV" ] && [ -z "$FIRST_RELEASE" ]; then
    WHY="origin has no $RELEASE tag (a failed swap leaves the build as the
       draft $RELEASE-next: publish that, or pass --first-release)"
else
    WHY=
fi
if [ -n "$WHY" ]; then
    [ -n "$DRY_RUN" ] || die "$WHY"
    echo "  $WHY"
    echo "  (--dry-run: listing the full history instead)"
    PREV=
fi

if [ -n "$PREV" ]; then
    HEADING="Changes since the last release"
    RANGE=$PREV..HEAD
else
    HEADING="Changes"
    RANGE=HEAD
fi

# Capped well inside GitHub's limit on a release's notes, which a whole
# history passes many times over and which fails the create after the upload.
MAX_CHANGES=300
TOTAL=$(git rev-list --no-merges --count "$RANGE")
CHANGES=$(git log --no-merges --pretty='- %s' -n "$MAX_CHANGES" "$RANGE")
[ "$TOTAL" -le "$MAX_CHANGES" ] ||
    CHANGES="$CHANGES
- ...and $((TOTAL - MAX_CHANGES)) earlier commits."

# Empty means HEAD is already what the release names -- a rebuild, not a
# mistake, so say so rather than publishing an empty heading.
[ -n "$CHANGES" ] || CHANGES="- Rebuilt from the same commit."

echo "  $(printf '%s\n' "$CHANGES" | wc -l | tr -d ' ') commits to list"

UPGRADE_NOTES=docs/podbox/upgrade-notes.md
NOTES=$(mktemp)
SIM_NOTES=$(mktemp)
BOOT_NOTES=$(mktemp)
VOICES_NOTES=$(mktemp)
trap 'rm -f "$NOTES" "$SIM_NOTES" "$BOOT_NOTES" "$VOICES_NOTES"' EXIT

{
    printf 'Built from `%s` on `%s`.\n\n' "$(git rev-parse HEAD)" "$BRANCH"
    printf '| file | player |\n| --- | --- |\n'
    for t in $TARGETS; do
        printf '| `%s` | %s |\n' "$(asset_name "$t")" "$(player_name "$t")"
    done
    printf '\nUnzip onto the root of the player. The `.map` files resolve a\n'
    printf 'crash address from this build and are not installed.\n\n'
    printf 'If your browser or antivirus will not download those, take the\n'
    printf '`-no-tools` zip for your player instead: the same firmware without\n'
    printf 'the Windows desktop tools in `.rockbox/tools/`.\n\n'
    printf 'Scrim and iClassic come inside the firmware zip, made for your\n'
    printf 'player'"'"'s screen; pick one under Settings > Appearance > Load Theme.\n\n'
    printf '**HiFi Walker H2, AIGO Eros Q and Surfans F20:** take `rockbox-h2.zip`\n'
    printf 'and follow the [H2 guide](https://github.com/%s/blob/master/docs/podbox/h2-guide.md).\n' "$SLUG"
    printf 'PodBox has had limited testing on these players, so treat it as a\n'
    printf 'beta. It is not for the AIGO Eros K or the AGPTek H3.\n\n'
    # What an owner should know before updating, written by hand and emptied
    # once it has gone out
    if grep -q '[^[:space:]]' "$UPGRADE_NOTES" 2>/dev/null; then
        printf '### Before you update\n\n'
        cat "$UPGRADE_NOTES"
        printf '\n'
    fi
    printf '### %s\n\n' "$HEADING"
    printf '%s\n' "$CHANGES"
} > "$NOTES"

{
    printf 'The same build, running on Windows. From `%s` on `%s`.\n\n' \
        "$(git rev-parse HEAD)" "$BRANCH"
    printf '| file | player it simulates |\n| --- | --- |\n'
    for t in $TARGETS; do
        printf '| `%s` | %s |\n' "$(sim_asset_name "$t")" "$(player_name "$t")"
    done
    printf '\nUnzip anywhere and run `rockboxui.exe`, keeping `simdisk\\` beside\n'
    printf 'it: that directory is the player'"'"'s storage, and `simdisk\\.rockbox`\n'
    printf 'is this build. Drop music into `simdisk\\` and the database will\n'
    printf 'find it. SDL is linked statically, so there are no DLLs to install.\n\n'
    printf 'Run it with `--debugwps` to trace skin parsing; F5 writes a\n'
    printf 'screendump into `simdisk\\`.\n\n'
    printf '### %s\n\n' "$HEADING"
    printf '%s\n' "$CHANGES"
} > "$SIM_NOTES"

# The voices are made for this build, so the notes say which commit; no
# commit list, since a voice changes only with the menus' words.
{
    printf 'Recorded voices for the menus, made for the PodBox build from\n'
    printf '`%s`, in twelve languages: English, English (US),\n' \
        "$(git rev-parse HEAD)"
    printf 'Deutsch, Français, Español, Italiano, Nederlands, Português\n'
    printf '(Brasil), Polski, Svenska, 日本語 and 简体中文.\n\n'
    printf '| file | player |\n| --- | --- |\n'
    for t in $TARGETS; do
        printf '| `%s` | %s |\n' "$(voices_asset_name "$t")" "$(player_name "$t")"
    done
    printf '\nUnzip onto the root of the player, so the `.rockbox` folder lands\n'
    printf 'on top of the one already there. The voice for the language chosen\n'
    printf 'in Settings > System > Language & Text > Language is the one used.\n\n'
    printf 'They are optional: without them the built-in voice speaks the\n'
    printf 'menus, in English. A voice file belongs to one build, so take these\n'
    printf 'again with each new firmware -- an old one is refused and the\n'
    printf 'built-in voice takes over.\n'
} > "$VOICES_NOTES"

# No commit list here either: the bootloader changes rarely, and is installed
# once rather than with every build.
{
    printf 'The PodBox bootloader for both players, with the Windows tools that\n'
    printf 'install it. From `%s`.\n\n' "$(git rev-parse HEAD)"
    printf 'With it the player starts PodBox even when the hold switch is on.\n'
    printf 'Hold Menu while it starts for Apple'"'"'s firmware.\n\n'
    printf 'Unzip `%s` anywhere and follow its `README.txt`:\n' "$BOOT_ASSET"
    printf 'run `install-5g.cmd` for an iPod Video 5G/5.5G, or\n'
    printf '`install-6g.cmd` for an iPod Classic 6G/7G. It is installed once;\n'
    printf 'updating PodBox does not replace it.\n\n'
    printf 'The iPod 4G, the iPod photo and the iPod mini start PodBox with\n'
    printf 'Rockbox'"'"'s own bootloader, which Rockbox Utility installs; this one\n'
    printf 'is not for them.\n'
    printf 'Nor is it for the HiFi Walker H2, AIGO Eros Q or Surfans F20, which\n'
    printf 'use Rockbox'"'"'s bootloader as their guide describes.\n'
} > "$BOOT_NOTES"

# ------------------------------------------------------------------- plan ---

cat <<PLAN

  releases   ${WITH_SIM:+$SIM_RELEASE, }${WITH_VOICES:+$VOICES_RELEASE, }$BOOT_RELEASE, then $RELEASE${DRAFT:+  (as -next drafts only)}${WITH_TOOLS:+, then Tools on GitHub Actions}
  commit     $COMMIT on $BRANCH
  repo       $SLUG
  targets    $TARGETS${WITH_SIM:+  (firmware and Windows simulator)}
  build in   $SERVER:$REMOTE_ROOT/$RELEASE

release notes
-------------
PLAN
cat "$NOTES"
echo

if [ -n "$WITH_SIM" ]; then
    echo "simulator release notes"
    echo "-----------------------"
    cat "$SIM_NOTES"
    echo
fi

if [ -n "$WITH_VOICES" ]; then
    echo "voices release notes"
    echo "--------------------"
    cat "$VOICES_NOTES"
    echo
fi

echo "bootloader release notes"
echo "------------------------"
cat "$BOOT_NOTES"
echo

if [ -n "$DRY_RUN" ]; then
    echo "(--dry-run: will build and verify, then stop before publishing)"
elif [ -z "$ASSUME_YES" ]; then
    printf 'Build this and replace the %s releases? [y/N] ' \
        "${WITH_SIM:+$SIM_RELEASE, }${WITH_VOICES:+$VOICES_RELEASE, }$BOOT_RELEASE, $RELEASE"
    read -r reply
    case "$reply" in
        y|Y|yes|YES) ;;
        *) die "aborted" ;;
    esac
fi

# ------------------------------------------------------------------ build ---

REMOTE_DIR=$REMOTE_ROOT/$RELEASE

say "Shipping the tree to $SERVER"
ssh "$SERVER" "rm -rf '$REMOTE_DIR' && mkdir -p '$REMOTE_DIR'"
git -c core.autocrlf=false -c core.eol=lf archive --format=tar HEAD | gzip -1 |
    ssh "$SERVER" "tar xzf - -C '$REMOTE_DIR'"

# An archive has no .git for tools/version.sh to ask, which then names the
# build by its date alone. docs/VERSION gives it the commit, so a player
# reports <commit>-<date> and the PodBox Installer can tell two releases of
# one day apart.
ssh "$SERVER" "echo '$(git rev-parse --short=10 HEAD)' > '$REMOTE_DIR/docs/VERSION'"

for target in $TARGETS; do
    say "Building $target"
    ssh "$SERVER" "cd '$REMOTE_DIR' && ./build-hw.sh $target"
done

# Empty under --no-sim, so every simulator loop below folds away to nothing.
SIM_TARGETS=
[ -z "$WITH_SIM" ] || SIM_TARGETS=$TARGETS

# $HOME/bin holds the x86_64-w64-mingw32-sdl2-config wrapper. configure looks
# for that cross-prefixed name before the plain one, and without it a Windows
# build links against whatever SDL the server has for itself.
for target in $SIM_TARGETS; do
    say "Building the $target simulator"
    ssh "$SERVER" "cd '$REMOTE_DIR' && PATH=\$HOME/bin:\$PATH ./build-sim.sh $target win"
done

# The desktop tools link against the Windows simulator, which is built after
# the firmware, so they are added here, into zips that already exist, as every
# bundle script does.
#
# Under --no-sim there is no simulator and so no tool, and the check below
# stops asking for one rather than failing a release that was never going to
# have it.
TOOL_WANT=
for target in $SIM_TARGETS; do
    say "Adding the desktop tools to $target"
    ssh "$SERVER" "cd '$REMOTE_DIR' && ./bundle-tools.sh build-hw-$target"
    TOOL_WANT=".rockbox/tools/soundscan.exe .rockbox/tools/database_pb.exe .rockbox/tools/artcache_pb.exe"
done

# Made inside each firmware build, whose language strings number them. The
# clip pool outlives the release directory, so only words that changed since
# the last release are synthesised again.
VOICE_TARGETS=
[ -z "$WITH_VOICES" ] || VOICE_TARGETS=$TARGETS
for target in $VOICE_TARGETS; do
    say "Making the $target voices"
    ssh "$SERVER" "cd '$REMOTE_DIR' && ./build-voices.sh build-hw-$target && \
        cp build-hw-$target/voices.zip $(voices_asset_name "$target")"
done

# The script checks its own zip's contents.
say "Building the bootloader installer"
ssh "$SERVER" "cd '$REMOTE_DIR' && ./build-bootloader.sh"
# The PodBox Installer downloads each bootloader as a file of its own, and
# a release asset has no folders to keep them in the zip's
ssh "$SERVER" "cd '$REMOTE_DIR' && unzip -o -j -q '$BOOT_ASSET' \
    $BOOT_FILES_IN_ZIP -d ."

# ----------------------------------------------------------------- verify ---
# A themeless zip installs happily and leaves the player looking broken, so each
# entry below is a file only a bundle script writes -- one that silently did
# nothing is caught. settings-help.txt matters most: without it every Explain
# menu entry shows nothing and nothing else looks wrong. The themes are named
# by theme_want(), and each zip is checked for the other screen's themes too,
# which would install fine and be wrong. A font licence is named as well:
# those texts are how the OFL notice reaches the player, and bundle-theme.sh
# only picks them up because it copies the whole theme directory.

say "Checking the zips"
for target in $TARGETS; do
    zip=$REMOTE_DIR/build-hw-$target/rockbox.zip
    case "$target" in
        ipod4g) wrong='\.rockbox/themes/(scrim|iclassic_square|scrim220|iclassic220|scrim138|iclassic138)\.cfg' ;;
        ipodcolor) wrong='\.rockbox/themes/(scrim|iclassic_square|scrim160|iclassic160|scrim138|iclassic138)\.cfg' ;;
        ipodmini1g) wrong='\.rockbox/themes/(scrim|iclassic_square|scrim160|iclassic160|scrim220|iclassic220)\.cfg' ;;
        *)      wrong='\.rockbox/themes/(scrim160|iclassic160|scrim220|iclassic220|scrim138|iclassic138)\.cfg' ;;
    esac
    # The H2's Bluetooth file comes from the owner's flash, by this tool
    btfile=
    [ "$target" != erosqnative ] || [ -z "$TOOL_WANT" ] ||
        btfile=.rockbox/tools/h2_btfile.exe
    ssh "$SERVER" "
        set -e
        [ -f '$zip' ] || { echo 'missing: $zip' >&2; exit 1; }
        [ -s '$REMOTE_DIR/build-hw-$target/rockbox.map' ] ||
            { echo 'missing: $target rockbox.map' >&2; exit 1; }
        if unzip -Z1 '$zip' | grep -qE '$wrong'; then
            echo '$target zip carries a theme made for another screen' >&2; exit 1
        fi
        for want in $(theme_want "$target") \
                    .rockbox/docs/settings-help.txt \
                    .rockbox/trim.config \
                    .rockbox/speech/cmudict.bin \
                    $(games_want "$target") \
                    $(video_want "$target") \
                    .rockbox/langs/english.vstrings \
                    .rockbox/fonts/LICENSE-Noto.txt \
                    $TOOL_WANT $btfile \
                    $(firmware_file "$target"); do
            unzip -l '$zip' | grep -q \"\$want\" ||
                { echo \"$target zip is missing \$want\" >&2; exit 1; }
        done
        printf '  %-10s ok  (%s)\n' '$target' \"\$(du -h '$zip' | cut -f1)\"
    "
done

# Every language, or the release would quietly ship without one -- Japanese
# needs the newer Piper, and is the one left out on a box without it.
for target in $VOICE_TARGETS; do
    asset=$(voices_asset_name "$target")
    n=$(ssh "$SERVER" "unzip -Z1 '$REMOTE_DIR/$asset'" | grep -c '[.]voice$' || true)
    [ "$n" -eq 12 ] || die "$asset has $n voices, not 12 -- see build-voices.sh"
    printf '  %-10s ok  (%s voices)\n' "$target" "$n"
done

# ------------------------------------------------------- PodBox Installer --
# build-info: each player's version, exactly as its zip will report it, and
# where to download everything. The version must carry the commit
# (docs/VERSION above); a date alone would make two releases of one day the
# same to the installer.

say "Writing the PodBox Installer's build-info"
OWNER=${SLUG%%/*}
REPO=${SLUG#*/}
PAGES=https://$OWNER.github.io/$REPO/installer
DOWNLOAD=https://github.com/$SLUG/releases/download
LISTS=https://raw.githubusercontent.com/$SLUG/master/installer
INSTALLER_PAGES=$(mktemp -d)
trap 'rm -f "$NOTES" "$SIM_NOTES" "$BOOT_NOTES" "$VOICES_NOTES"; rm -rf "$INSTALLER_PAGES"' EXIT

# A new installer is announced only when its code changed since the last
# release; otherwise the version already published stands.
INSTALLER_VERSION=
INSTALLER_BUILD=
if [ -n "$WITH_INSTALLER" ] && { [ -z "$PREV" ] ||
        ! git diff --quiet "$PREV" HEAD -- utils/rbutilqt utils/CMakeLists.txt \
            utils/cmake tools/h2_btfile; }; then
    INSTALLER_BUILD=1
    INSTALLER_VERSION=$(date -u +%y%m%d)
else
    INSTALLER_VERSION=$(ssh "$SERVER" "curl -fsSL '$PAGES/build-info'" 2>/dev/null |
        sed -n '/^\[installer\]/,/^\[/s/^version=//p' || true)
fi

{
    printf '[general]\n'
    printf 'themes_url=%s\n' "$LISTS"
    printf 'themes_info_url=%s/themes-%%TARGET%%.ini\n' "$LISTS"
    printf 'games_info_url=%s/games.ini\n\n' "$LISTS"
    printf '[release]\n'
    VERSIONS=
    for target in $TARGETS; do
        v=$(ssh "$SERVER" "unzip -p '$REMOTE_DIR/build-hw-$target/rockbox.zip' \
            .rockbox/rockbox-info.txt" | sed -n 's/^Version: *//p' | tr -d '\r')
        case "$v" in
            [0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f]*-[0-9][0-9][0-9][0-9][0-9][0-9]) ;;
            *) die "$target reports version '$v', not <commit>-<date>" ;;
        esac
        printf '%s=%s,%s/%s/%s\n' "$target" "$v" "$DOWNLOAD" "$RELEASE" \
            "$(asset_name "$target")"
        VERSIONS="$VERSIONS $v"
    done
    # Shown beside the player's name: 3 is Stable
    printf '\n[status]\n'
    for target in $TARGETS; do
        printf '%s=3\n' "$target"
    done
    # One zip per player holds every language, so the installer offers it
    # once
    printf '\n[voices]\n'
    for v in $(printf '%s\n' $VERSIONS | sort -u); do
        printf '%s=english\n' "$v"
    done
    printf '\n[voice_urls]\n'
    for target in $TARGETS; do
        printf '%s=%s/%s/%s\n' "$target" "$DOWNLOAD" "$VOICES_RELEASE" \
            "$(voices_asset_name "$target")"
    done
    # The 4G, photo, mini and H2 family take Rockbox's bootloaders, named
    # under this; the Classic's and Video's are full URLs in the installer
    printf '\n[bootloader]\ndownload_url=https://download.rockbox.org/bootloader\n'
    printf '\n[notes]\n'
    printf 'upgrade_url=%s/upgrade-notes.md\n' "$PAGES"
    printf 'changes_url=%s/changes.md\n' "$PAGES"
    printf '\n[installer]\n'
    printf 'version=%s\n' "$INSTALLER_VERSION"
    printf 'url=https://github.com/%s/releases/tag/Installer\n' "$SLUG"
} > "$INSTALLER_PAGES/build-info"
cp "$UPGRADE_NOTES" "$INSTALLER_PAGES/upgrade-notes.md"
printf '%s\n' "$CHANGES" > "$INSTALLER_PAGES/changes.md"
sed -n '/^\[release\]/,/^$/p' "$INSTALLER_PAGES/build-info" | sed 's/^/  /'

# Cut from the zip just checked, so the two differ by .rockbox/tools/ and
# nothing else. Under --no-sim there are no tools, and the copy is the same zip.
say "Packing the zips without the desktop tools"
for target in $TARGETS; do
    asset=$(notools_asset_name "$target")
    ssh "$SERVER" "
        set -e
        cd '$REMOTE_DIR'
        cp build-hw-$target/rockbox.zip '$asset'
        if unzip -Z1 '$asset' | grep -q '^\.rockbox/tools/'; then
            zip -dq '$asset' '.rockbox/tools/*'
        fi
        if unzip -Z1 '$asset' | grep -qiE '\.(exe|dll)\$|^\.rockbox/tools/'; then
            echo '$asset still carries the desktop tools' >&2; exit 1
        fi
        unzip -l '$asset' | grep -q $(firmware_file "$target") ||
            { echo '$asset is missing $(firmware_file "$target")' >&2; exit 1; }
        printf '  %-10s ok  (%s)\n' '$target' \"\$(du -h '$asset' | cut -f1)\"
    "
done

# The simulator ships as one file holding both halves: the exe, and the
# simdisk/ beside it that build-sim.sh has already unpacked this build into.
# Separating them would let somebody run last month's exe against this month's
# .rockbox. Packed here rather than at publish time so --dry-run exercises it.
[ -z "$SIM_TARGETS" ] || say "Packing the simulators"
for target in $SIM_TARGETS; do
    asset=$(sim_asset_name "$target")
    ssh "$SERVER" "
        set -e
        cd '$REMOTE_DIR/build-sim-$target-win32'
        [ -f rockboxui.exe ] || { echo 'missing: $target rockboxui.exe' >&2; exit 1; }
        [ -f simdisk/.rockbox/themes/$(sim_theme "$target").cfg ] ||
            { echo '$target simulator has no theme in simdisk' >&2; exit 1; }
        rm -f '../$asset'
        zip -qr '../$asset' rockboxui.exe simdisk
        printf '  %-14s ok  (%s)\n' '$target sim' \"\$(du -h '../$asset' | cut -f1)\"
    "
done

say "Fetching copies to dist/"
mkdir -p dist
for target in $TARGETS; do
    scp "$SERVER:$REMOTE_DIR/build-hw-$target/rockbox.zip" \
        "dist/$(asset_name "$target")"
    scp "$SERVER:$REMOTE_DIR/build-hw-$target/rockbox.map" \
        "dist/$(map_name "$target")"
    asset=$(notools_asset_name "$target")
    scp "$SERVER:$REMOTE_DIR/$asset" "dist/$asset"
done
for target in $SIM_TARGETS; do
    asset=$(sim_asset_name "$target")
    scp "$SERVER:$REMOTE_DIR/$asset" "dist/$asset"
done
scp "$SERVER:$REMOTE_DIR/$BOOT_ASSET" "dist/$BOOT_ASSET"

if [ -n "$DRY_RUN" ]; then
    # the Arcade's repositories made and checked from this build, as they
    # would be published
    [ -z "$WITH_ARCADE" ] || ./release-arcade.sh --server "$SERVER" \
        --remote-dir "$REMOTE_DIR" --commit "$(git rev-parse HEAD)" \
        --installer "$INSTALLER_PAGES" --dry-run
    say "Dry run: built and verified, nothing published"
    echo "  zips in dist/"
    exit 0
fi

# ---------------------------------------------------------------- publish ---
# Everything below this line is visible outside, and is deliberately last.
#
# Each release is first uploaded as a draft named <release>-next while the old
# one still stands, all four before any is replaced. A draft has no tag until
# it is published, so a failed upload leaves every release and tag as it was
# -- and the `latest` tag keeps the next run's notes to what is new. Then each
# swap deletes the old release and its tag, and renames and publishes the
# draft. A failure inside a swap leaves that build as its draft; publish it by
# hand with
#   gh release edit <release>-next --repo <slug> --tag <release> --draft=false
# adding --latest for `latest` and --latest=false for the others. --draft
# stops after the uploads.
#
# The swaps go simulator, voices, bootloader, then firmware. Only the
# firmware is marked Latest, the release the repository's front page offers;
# the others pass --latest=false, because GitHub otherwise moves the badge to
# each release as it is published. A visitor must land on the build, not on
# the simulator or the bootloader.

SHA=$(git rev-parse HEAD)

# --repo is REQUIRED on every gh call here and must not be dropped. gh infers
# the repo from the origin of the checkout it runs in, and the server's origin
# is upstream Rockbox, not this fork -- so an inferred release would target the
# wrong repo. (CLAUDE.md's "no --repo" note describes running gh on the local
# machine, where origin *is* the fork. It does not apply on the server.)
#
# A swap deletes the old release and its tag before the draft takes the tag.
# Publishing a draft under an existing tag reuses it rather than moving it, so
# a leftover tag would publish these zips against an older commit. The second
# delete covers a tag left behind by a run that died between the two; it goes
# through gh rather than `git push --delete` because this script may itself be
# running on the server, where the fork is an https remote with no
# credentials -- a push there fails silently and leaves the stale tag to be
# reused.
#
# --target names the commit each new tag is created at, on GitHub. Nothing tags
# locally: a rolling tag left in the dev checkout only goes stale.

# stage_release NAME TITLE NOTES ASSET...: NAME-next, as a draft, from files
# already in $REMOTE_DIR
stage_release() {
    name=$1 title=$2 notes=$3
    shift 3
    say "Uploading $name as the draft $name-next"
    ssh "$SERVER" "gh release delete '$name-next' --repo '$SLUG' --yes \
        2>/dev/null || true"
    scp -q "$notes" "$SERVER:$REMOTE_DIR/$name-notes.md"
    ssh "$SERVER" "cd '$REMOTE_DIR' && \
        gh release create '$name-next' \
        --repo '$SLUG' \
        --target '$SHA' \
        --title '$title' \
        --notes-file '$name-notes.md' \
        --draft \
        $*"
}

# tag_sha NAME: the commit GitHub's tag NAME names, empty if there is none.
# gh api prints a 404's error body on stdout, so only a success is echoed.
tag_sha() {
    ssh "$SERVER" "sha=\$(gh api 'repos/$SLUG/git/ref/tags/$1' \
        --jq '.object.sha // empty' 2>/dev/null) && echo \"\$sha\"" || true
}

# swap_release NAME LATEST: NAME replaced by its draft; LATEST is --latest or
# --latest=false
swap_release() {
    name=$1 latest=$2
    say "Replacing the $name release"
    ssh "$SERVER" "gh release delete '$name' --repo '$SLUG' --yes \
        --cleanup-tag || true"
    ssh "$SERVER" "gh api --method DELETE --silent \
        'repos/$SLUG/git/refs/tags/$name' 2>/dev/null || true"
    # gh release edit reuses a tag that survived the deletes, so the draft
    # would publish against that tag's old commit.
    left=$(tag_sha "$name")
    [ -z "$left" ] || [ "$left" = "$SHA" ] ||
        die "the $name tag survived its deletion and names $left; delete it
  (git push origin --delete $name) and publish $name-next by hand"
    ssh "$SERVER" "gh release edit '$name-next' --repo '$SLUG' \
        --tag '$name' --draft=false $latest"
    [ "$(tag_sha "$name")" = "$SHA" ] ||
        die "$name is published but its tag does not name $SHA; check it at
  https://github.com/$SLUG/releases/tag/$name"
    say "Published $COMMIT as $name"
    echo "  https://github.com/$SLUG/releases/tag/$name"
}

[ -z "$SIM_TARGETS" ] ||
    stage_release "$SIM_RELEASE" 'Windows simulator' "$SIM_NOTES" \
        "$(assets sim_asset_name)"

[ -z "$VOICE_TARGETS" ] ||
    stage_release "$VOICES_RELEASE" 'Voices' "$VOICES_NOTES" \
        "$(assets voices_asset_name)"

stage_release "$BOOT_RELEASE" 'Bootloader installer' "$BOOT_NOTES" \
    "$BOOT_ASSET" "$BOOT_FILES"

# Every target produces a file called rockbox.zip, so they must be renamed
# BEFORE upload. gh's `file#text` syntax does not do this -- it sets a display
# label and leaves the asset name as the filename, so uploading that way sends
# assets all named rockbox.zip and the second one collides.
for target in $TARGETS; do
    ssh "$SERVER" "cd '$REMOTE_DIR' && \
        cp build-hw-$target/rockbox.zip $(asset_name "$target") && \
        cp build-hw-$target/rockbox.map $(map_name "$target")"
done
stage_release "$RELEASE" 'Latest build' "$NOTES" \
    "$(assets asset_name)" "$(assets notools_asset_name)" \
    "$(assets map_name)"

if [ -n "$DRAFT" ]; then
    say "Uploaded $COMMIT as drafts; nothing published"
    echo "  each is <release>-next; publish one with"
    echo "  gh release edit <release>-next --repo $SLUG --tag <release> --draft=false"
    echo "  local copies in dist/"
    exit 0
fi

[ -z "$SIM_TARGETS" ] || swap_release "$SIM_RELEASE" --latest=false
[ -z "$VOICE_TARGETS" ] || swap_release "$VOICES_RELEASE" --latest=false
swap_release "$BOOT_RELEASE" --latest=false
swap_release "$RELEASE" --latest

echo "  local copies in dist/"

# The fetch tools are Python built by PyInstaller, which makes executables
# only for the system it runs on, so a workflow builds them on Windows and
# macOS runners and replaces the Tools release itself. Started on the tag
# just published, so the tools are built from the same commit. Not waited
# for: it takes several minutes, and a failure there leaves the firmware
# release as it is.
if [ -n "$WITH_TOOLS" ]; then
    if ssh "$SERVER" "gh workflow run fetch-tools.yml --repo '$SLUG' --ref '$RELEASE' -f publish=true"; then
        echo "  Tools: building on GitHub Actions -- https://github.com/$SLUG/actions/workflows/fetch-tools.yml"
    else
        echo "  Tools: could not start the workflow; run it from the Actions tab" >&2
    fi
fi

# The PodBox Installer, the same way, and only when its code changed: an
# unchanged installer rebuilt would be announced to everyone as new.
if [ -n "$INSTALLER_BUILD" ]; then
    if ssh "$SERVER" "gh workflow run installer.yml --repo '$SLUG' --ref '$RELEASE' -f publish=true"; then
        echo "  Installer: building on GitHub Actions -- https://github.com/$SLUG/actions/workflows/installer.yml"
    else
        echo "  Installer: could not start the workflow; run it from the Actions tab" >&2
    fi
fi

# The Arcade's side, from the same commit: published after the firmware,
# so @latest never builds for a firmware not yet out
[ -z "$WITH_ARCADE" ] || ./release-arcade.sh --server "$SERVER" \
    --remote-dir "$REMOTE_DIR" --commit "$SHA" --installer "$INSTALLER_PAGES"

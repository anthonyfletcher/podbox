#!/bin/sh
# Bundle this fork's themes into a rockbox.zip produced by `make zip`, and make
# scrim the first-boot default via a shipped default-config.cfg (applied before
# any compiled DEFAULT_WPSNAME / DEFAULT_SBSNAME fallback takes effect).
#
# The firmware zip carries Scrim and iClassic, each in the version made for
# the player's screen.
#
# This lives here rather than in tools/buildzip.pl so that file stays as close
# to upstream as possible. `make zip` alone produces a themeless zip;
# every path that ships a build must run this afterwards.
#
# Usage: run from inside a build dir, or pass the build dir as an argument.
set -e

ROOT="$(cd "$(dirname "$0")" && pwd)"
BUILDDIR="$(cd "${1:-.}" && pwd)"
ZIP="$BUILDDIR/rockbox.zip"

if [ ! -f "$ZIP" ]; then
    echo "bundle-theme.sh: no rockbox.zip in $BUILDDIR -- run 'make zip' first" >&2
    exit 1
fi

# themes/<name>/.rockbox already has the on-device layout, so it merges on copy.
# Named rather than globbed, or a `git merge rockbox/master` would quietly start
# shipping stock themes that were never converted. Trap: two themes shipping
# different files under one name resolve to whichever copies last -- check for
# filename collisions before adding a theme here. Scrim goes last: its
# 24x24-icons.fnt is iClassic Square's with one more glyph, so its copy serves
# both.
#
# The iPod 4G's 160x128 greyscale screen takes Scrim 160 and iClassic 160
# instead, with a first-boot config of its own: Scrim's would start it on
# Scrim's skins and 18px fonts. The iPod photo's 220x176 screen takes Scrim
# 220 the same way, and the iPod mini's 138x110 Scrim 138 and iClassic 138.
MODEL="$(sed -n 's/^export MODELNAME=//p' "$BUILDDIR/Makefile" 2>/dev/null)"
if [ "$MODEL" = ipod4g ]; then
    THEMES="iclassic160 scrim160"
    DEFAULT_CONFIG="default-config-ipod4g.cfg"
elif [ "$MODEL" = ipodcolor ]; then
    THEMES="iclassic220 scrim220"
    DEFAULT_CONFIG="default-config-ipodcolor.cfg"
elif [ "$MODEL" = ipodmini1g ]; then
    THEMES="iclassic138 scrim138"
    DEFAULT_CONFIG="default-config-ipodmini1g.cfg"
else
    THEMES="iclassic_square scrim"
    DEFAULT_CONFIG="default-config.cfg"
fi
#
# default-config.cfg is the build's first-boot config, not part of any theme,
# so it sits beside them rather than inside one.
STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT
mkdir -p "$STAGE/.rockbox"
for theme in $THEMES; do
    if [ ! -d "$ROOT/themes/$theme/.rockbox" ]; then
        echo "bundle-theme.sh: themes/$theme/.rockbox is missing" >&2
        exit 1
    fi
    cp -R "$ROOT/themes/$theme/.rockbox/." "$STAGE/.rockbox/"
done
# The firmware reads this only when the player has no config.cfg of its own,
# so shipping it never takes an existing player's settings with it. Never
# ship config.cfg itself: that file is the device's, and an install that
# overwrites or deletes it resets the player.
cp "$ROOT/themes/$DEFAULT_CONFIG" "$STAGE/.rockbox/default-config.cfg"
# A `theme:` line only records the name, so the 4G's, photo's and mini's take
# their Scrim's settings from the theme itself rather than a copy that could
# drift
if [ "$MODEL" = ipod4g ]; then
    cat "$ROOT/themes/scrim160/.rockbox/themes/scrim160.cfg" \
        >> "$STAGE/.rockbox/default-config.cfg"
elif [ "$MODEL" = ipodcolor ]; then
    cat "$ROOT/themes/scrim220/.rockbox/themes/scrim220.cfg" \
        >> "$STAGE/.rockbox/default-config.cfg"
elif [ "$MODEL" = ipodmini1g ]; then
    cat "$ROOT/themes/scrim138/.rockbox/themes/scrim138.cfg" \
        >> "$STAGE/.rockbox/default-config.cfg"
fi

# Faces the firmware itself needs, which is not the same as the ones a theme
# brings.
mkdir -p "$STAGE/.rockbox/fonts"
cp "$ROOT/apps-ipod/fonts/"*.fnt "$STAGE/.rockbox/fonts/"
# The licence texts go with them: scrim ships copies of both, so a theme
# change that dropped them would take the only copy on the player with it.
cp "$ROOT/apps-ipod/fonts/"LICENSE-*.txt "$STAGE/.rockbox/fonts/"

# The other faces the core names by path live in scrim's folder rather than
# beside the binary, so each is named here as well as arriving with the theme
# above: shipped only as part of scrim, one would leave the device the moment
# the theme stopped using it, and the screen that named it falls back to the
# system font without saying so. The check makes that a build failure instead.
CORE_FONTS="26-noto-sans-medium.fnt 18-noto-sans-bold.fnt 18-noto-sans.fnt
            12-noto-sans.fnt 24x24-icons.fnt"
for font in $CORE_FONTS; do
    if [ ! -f "$ROOT/themes/scrim/.rockbox/fonts/$font" ]; then
        echo "bundle-theme.sh: the core loads $font; scrim dropped it" >&2
        exit 1
    fi
    cp "$ROOT/themes/scrim/.rockbox/fonts/$font" "$STAGE/.rockbox/fonts/"
done
# The iPod photo's Playback Report takes two faces more, a size down, which
# live in Scrim 220's folder
if [ "$MODEL" = ipodcolor ]; then
    for font in 16-noto-sans-bold.fnt 14-noto-sans.fnt; do
        if [ ! -f "$ROOT/themes/scrim220/.rockbox/fonts/$font" ]; then
            echo "bundle-theme.sh: the core loads $font; scrim220 dropped it" >&2
            exit 1
        fi
        cp "$ROOT/themes/scrim220/.rockbox/fonts/$font" "$STAGE/.rockbox/fonts/"
    done
fi

# The default iconset. buildzip.pl creates icons/ but copies nothing into it,
# and DEFAULT_ICONSET ("tango_icons.16x16", settings_list.c) names this file.
# Without it load_icons() fails silently and every icon falls back to the
# compiled-in bm_default_icons, which is 6x8 -- a blob at 320x240. The viewers
# set goes with it for the same reason.
mkdir -p "$STAGE/.rockbox/icons"
cp "$ROOT/icons/tango_icons.16x16.bmp" "$STAGE/.rockbox/icons/"
cp "$ROOT/icons/tango_icons_viewers.16x16.bmp" "$STAGE/.rockbox/icons/"
# Now Playing's album art while a computer plays through the USB sound card
cp "$ROOT/icons/line_in.png" "$STAGE/.rockbox/icons/"

(cd "$STAGE" && zip -qr "$ZIP" .rockbox)

# Upstream buildzip.pl copies the classic_statusbar theme straight out of
# wps/ rather than going through WPSLIST, so it lands in the zip even though
# it is not one of the themes above. Drop the directory and the two loose .sbs
# files it writes alongside (the trailing slash pattern does not match those).
zip -qd "$ZIP" '.rockbox/wps/classic_statusbar/*' >/dev/null 2>&1 || true
zip -qd "$ZIP" '.rockbox/wps/classic_statusbar.sbs' \
               '.rockbox/wps/classic_statusbar.rsbs' >/dev/null 2>&1 || true

# Same problem, different directory: buildzip.pl reads the plugin data files
# from $ROOT/apps/plugins by a hardcoded path, ignoring --appsdir. This fork
# has no plugin system, but it keeps upstream's apps/ tree so that merges from
# Rockbox apply cleanly -- so buildzip still finds ~380 KB of Lua scripts,
# level files and viewer config and ships them for a loader that is not there.
# viewers.config goes the same way: filetypes.c compiles the extension-to-
# viewer mapping in, and nothing reads the file any more.
zip -qd "$ZIP" '.rockbox/rocks/*' '.rockbox/rocks/' >/dev/null 2>&1 || true
zip -qd "$ZIP" '.rockbox/viewers.config' >/dev/null 2>&1 || true

echo "bundled$(for t in $THEMES; do printf ' %s' "$t"; done) + default-config.cfg into $ZIP"

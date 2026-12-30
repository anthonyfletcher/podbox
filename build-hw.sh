#!/bin/sh
set -e
cd "$(dirname "$0")"

TARGET="${1:-ipod6g}"

case "$TARGET" in
    ipod6g|6g)  TARGET=ipod6g ;;
    ipodvideo|5g) TARGET=ipodvideo ;;
    ipod4g|4g)  TARGET=ipod4g ;;
    ipodcolor|photo) TARGET=ipodcolor ;;
    ipodmini1g|mini) TARGET=ipodmini1g ;;
    erosqnative|h2) TARGET=erosqnative ;;
    *)
        echo "Usage: $0 [ipod6g|6g|ipodvideo|5g|ipod4g|4g|ipodcolor|photo|ipodmini1g|mini|erosqnative|h2]"
        echo "  ipod6g / 6g      iPod Classic 6G/7G (default)"
        echo "  ipodvideo / 5g   iPod Video 5G/5.5G"
        echo "  ipod4g / 4g      iPod 4G, greyscale"
        echo "  ipodcolor / photo  iPod photo / colour"
        echo "  ipodmini1g / mini  iPod mini 1st generation"
        echo "  erosqnative / h2   HiFi Walker H2"
        exit 1
        ;;
esac

BUILDDIR="build-hw-${TARGET}"

rm -rf "$BUILDDIR"
mkdir "$BUILDDIR"
cd "$BUILDDIR"
../tools/configure --target="$TARGET" --type=n --appsdir=apps-ipod

# nproc on Linux, sysctl on macOS, 4 if neither answers. Without a value make
# would take -j with no argument and fork unbounded jobs.
JOBS=$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)
make -j"$JOBS"
make zip
sh ../tools/check-zip-langs.sh rockbox.zip
../bundle-theme.sh
../bundle-help.sh
../bundle-trim.sh
../bundle-speech.sh
../bundle-font.sh
../bundle-games.sh
../bundle-video.sh
../bundle-web.sh
../bundle-tools.sh

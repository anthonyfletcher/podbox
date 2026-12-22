#!/bin/sh
# Put the iPod Video's VideoCore image into a rockbox.zip produced by
# `make zip`: .rockbox/bcmvideo.bin, the program the BCM2722 runs while a
# video plays (firmware/target/arm/ipod/video/bcmfw/README.md).
#
# The iPod Video only; on any other player this adds nothing. Without it a
# video on the iPod Video does not play ("Video decoder missing"); nothing
# else misbehaves.
#
# Usage: run from inside a build dir, or pass the build dir as an argument.
set -e

ROOT="$(cd "$(dirname "$0")" && pwd)"
BUILDDIR="$(cd "${1:-.}" && pwd)"
ZIP="$BUILDDIR/rockbox.zip"
IMAGE="$ROOT/firmware/target/arm/ipod/video/bcmfw/bcmvideo.bin"

if [ ! -f "$ZIP" ]; then
    echo "bundle-video.sh: no rockbox.zip in $BUILDDIR -- run 'make zip' first" >&2
    exit 1
fi
if [ "$(sed -n 's/^export MODELNAME=//p' "$BUILDDIR/Makefile")" != ipodvideo ]; then
    echo "bundle-video.sh: not an iPod Video, nothing to add"
    exit 0
fi

STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT
mkdir -p "$STAGE/.rockbox"
cp "$IMAGE" "$STAGE/.rockbox/bcmvideo.bin"
(cd "$STAGE" && zip -qr "$ZIP" .rockbox)

echo "bundled the VideoCore image into $ZIP"

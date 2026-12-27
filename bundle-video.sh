#!/bin/sh
# Put the iPod Video's VideoCore images into a rockbox.zip produced by
# `make zip`: .rockbox/bcmvideo.bin and .rockbox/bcmvideo-mp4v.bin, the
# programs the BCM2722 runs while an H.264 or an MPEG-4 video plays
# (firmware/target/arm/ipod/video/bcmfw/README.md).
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
IMAGE_MP4V="$ROOT/firmware/target/arm/ipod/video/bcmfw/bcmvideo-mp4v.bin"
IMAGE_CFB="$ROOT/firmware/target/arm/ipod/video/bcmfw/bcmcfb.bin"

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
cp "$IMAGE_MP4V" "$STAGE/.rockbox/bcmvideo-mp4v.bin"
cp "$IMAGE_CFB" "$STAGE/.rockbox/bcmcfb.bin"
(cd "$STAGE" && zip -qr "$ZIP" .rockbox)

echo "bundled the VideoCore images into $ZIP"

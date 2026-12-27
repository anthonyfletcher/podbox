#!/bin/sh
# GNU General Public License (version 2+)
#
# Builds the carousel bench's VideoCore image, ../bcmcfb.bin, from this
# directory and a pristine ProkBox5g tree at d8685854 (the one the video
# image is built from; ../README.md has the toolchain). Its bcmfw/ and
# tools/bcmre/ are copied first, so it stays pristine.
#
# Usage: VC4_GCC=.../vc4-elf-gcc VC2CC_LIB=.../libgcc \
#            sh build.sh <prokbox5g tree> [scratch dir]
# Then, to check the renderer before it goes on a player:
#   cc -O2 -I../../../../../../../apps-ipod/screens/covers -o cfb_host \
#       host_test.c cfb.c && ./cfb_host 1 400 120 <dir>
#   python3 <scratch>/bcmfw/cfb/cfb_sim.py 1 400 120 4
# Both print crc0 and crc1, and they must agree with each other and with
# want_crc() in apps-ipod/screens/system/bcm_carousel_bench.c.
# host_motion.c checks the live motion handed over (its header has the
# command): it must report no frame differing.
set -e

HERE="$(cd "$(dirname "$0")" && pwd)"
# the carousel's core, from the PodBox tree this directory is in
CORE="$HERE/../../../../../../../apps-ipod/screens/covers/carousel_core.c"
TREE="$(cd "$1" && pwd)"
WORK="${2:-$(mktemp -d)}"

mkdir -p "$WORK/tools"
cp -a "$TREE/bcmfw" "$WORK/"
cp -a "$TREE/tools/bcmre" "$WORK/tools/"
mkdir -p "$WORK/bcmfw/cfb"
cp "$HERE"/cfb.c "$HERE"/cfb.h "$HERE"/cfb_cmd.c "$HERE"/cfb_sim.py \
   "$CORE" "$WORK/bcmfw/cfb/"
(cd "$WORK" && python3 "$HERE/hooks.py" &&
 python3 bcmfw/build.py --out "$WORK/build/cfb" -D BCMFW_CFB=1 \
     -D BCMFW_CLOCK_CMD=1)
cp "$WORK/build/cfb/bcmfw.bin" "$HERE/../bcmcfb.bin"
echo "wrote $HERE/../bcmcfb.bin ($WORK)"

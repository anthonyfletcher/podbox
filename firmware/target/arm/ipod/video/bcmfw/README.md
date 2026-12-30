# The iPod Video's VideoCore image

`bcmvideo.bin` is the program the iPod Video's BCM2722 runs while a video
plays: an H.264 decoder, the picture's colour conversion and scaling, and
the panel driver. It is ProkBox5g's merged video image,
`bcmfw/video/bcmvideo-jobs.bin` at ProkBox5g commit `d8685854` (0.9.0),
with `podbox.patch` applied: 218,296 bytes, FNV-1a `75546649`.

The patch is what lets 640x480 keep up on the 5G. Each picture is decoded
in internal SRAM and copied to its frame in SDRAM in bands while the next
one decodes; the rows of the reference around the row being decoded are
copied into SRAM ahead of it; each packet is copied into SRAM before it is
decoded; and a dropped picture is passed over in the FIFO instead of
restarting the session. The player asks for all of it at `OPEN`
(`HP_OPEN_SRAM_WORK`, `HP_OPEN_REFWIN`, `HP_OPEN_STAGE`, `HP_FEED_DROP` in
`hostproto.h`). In `HP_MODE_FIT` the patch also shows a picture as large
as the screen takes it, keeping its shape, as the Classic does: by the 2:1
box at exactly twice the screen's size, otherwise by the nearest pixel. The image is GPL version 2 or later, Copyright (C) 2026
prokopto-dev; its source is ProkBox5g's `bcmfw/` directory at that commit,
<https://github.com/prokbox/prokbox5g/tree/d8685854/bcmfw>, with this
patch.

`bcmvideo-mp4v.bin` is the same image with PodBox's MPEG-4 Part 2 decoder,
`lib/mp4v`, in the H.264 decoder's place: 185,192 bytes, FNV-1a
`7fee23f1`. The player loads it for an MPEG-4 or H.263 video, and asks it with
`HP_OPEN_HALF` to decode a picture larger than the screen at half size,
which fits the SRAM and keeps up at 640x480. A video with B-frames is
opened with `HP_OPEN_BVOPS`: the decoder gets a third frame and outputs
each reference when the next is decoded, and the last at the end.

## Building it

It needs ProkBox5g's tools at that commit and a VideoCore IV GCC:
puppeh/gcc-vc4 at `0fe4b83` (GCC 6.2.1), built as `vc4-elf` with
`--enable-languages=c --without-headers`. There is no VideoCore assembler:
`tools/bcmre/vc2cc.py` turns GCC's assembly text into the image, and
`tools/bcmre/vc2libgcc.py` makes the libgcc helpers it needs from the log
of a `make all-target-libgcc` (an assembler that writes empty objects is
enough to get that log).

```sh
cd prokbox5g                        # at d8685854
patch -p1 < podbox.patch
VC4_GCC=.../vc4-elf-gcc VC2CC_LIB=.../libgcc python3 bcmfw/mkvideo.py
# bcmfw/video/bcmvideo-jobs.bin is bcmvideo.bin
cp <podbox>/lib/mp4v/*.c <podbox>/lib/mp4v/*.h bcmfw/mp4v/
VC4_GCC=... VC2CC_LIB=... python3 bcmfw/mkmp4v.py
# bcmfw/video/bcmvideo-mp4v.bin is bcmvideo-mp4v.bin
```

A byte-identical build needs the qsort GCC was built against on ProkBox's
side (macOS, FreeBSD's): GCC 6 sorts with comparators that are not total
orders, so a glibc host's code differs in a few instructions. Preload a
FreeBSD `qsort` into the compiler to match.

`bundle-video.sh` puts both images in the iPod Video's zip, in
`.rockbox/`.

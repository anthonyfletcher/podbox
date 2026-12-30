# Video guide

The iPod Video and the Classic play H.264 and MPEG-4 video up to 640x480, in `.m4v`, `.mov`,
`.mp4`, `.mkv`, `.avi` or `.3gp`, with the sound in AAC, MP3, AC-3, FLAC, Opus or uncompressed. The README's
[Setting up your library](../../README.md#setting-up-your-library) says where to put videos so Videos sorts
them; this guide is for getting a video the player will play.

## What plays

An H.264 picture must be **Baseline**, at level 3.0 or below, with one reference frame, as
Apple's own firmware required. Most downloads are Main or High profile, and need converting
first. **Videos** lists only the videos that play: one that does not is left out, and opening it
from **Files** says which rule it breaks.

An MPEG-4 picture (MPEG-4 Part 2, which ffmpeg calls `mpeg4`) may have B-frames and MPEG
quantisation, as DivX and Xvid write it, in an `.avi`, `.mp4`, `.m4v` or `.mkv`. Quarter-pel and
GMC, which some Xvid encodes use, do not play. An `.avi`'s sound plays when it is MP3, MP2 or
AC-3. DivX 3 (`DIV3`) and H.264 in an `.avi` need converting.

A `.3gp` from an old phone or camera usually holds H.263 (ffmpeg's `h263`), which plays at
128x96, 176x144 or 352x288. Its sound is often AMR, which does not play: the picture plays
without it. To keep the sound, convert only the sound, which leaves the picture as it was:

```
ffmpeg -i in.3gp -c:v copy -c:a aac -b:a 64k out.3gp
```

## Converting with ffmpeg

[ffmpeg](https://ffmpeg.org/download.html) converts almost anything. For the screen's own
320x240:

```
ffmpeg -i in.mp4 -c:v libx264 -profile:v baseline -level 3.0 -refs 1 -crf 23 \
       -vf "scale=320:240:force_original_aspect_ratio=decrease,pad=320:240:(ow-iw)/2:(oh-ih)/2" \
       -c:a aac -b:a 128k -movflags +faststart out.m4v
```

On Windows, put the command on one line, without the `\`.

- `-crf` sets the quality: lower is better and larger. 20 to 26 suits the screen.
- For 640x480, the most the players take, change both `320:240` to `640:480`. The file is
  larger.
- For MPEG-4 in place of H.264, replace `-c:v libx264 -profile:v baseline -level 3.0 -refs 1
  -crf 23` with `-c:v mpeg4 -bf 0 -q:v 4`. H.264 looks better at the same size.

## Matroska files

A `.mkv` is read whole before it plays, which takes longer the longer the file. If it is
already Baseline, copy it into an `.m4v` without converting, which takes seconds:

```
ffmpeg -i film.mkv -c copy film.m4v
```

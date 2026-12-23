# lib/h264bp

ProkBox5g's H.264 Baseline decoder (`bcmfw/h264/` at ProkBox5g commit
`d8685854`, with `firmware/target/arm/ipod/video/bcmfw/podbox.patch`),
built as portable C for players that decode video on their CPU. The
VideoCore vector kernels and their files are left out; the C kernels are
the decoder's own reference versions. GPL version 2 or later, Copyright (C)
2026 prokopto-dev.

#!/usr/bin/env python3
# GNU General Public License (version 2+)
#
# The carousel bench's renderer in ProkBox5g's vc2sim: the two check frames
# CMD_CFB checksums, against the host build's (host_test.c), and scroll
# frames with their instruction counts turned into time at 27 and 150 MHz.
#
# Usage, from the ProkBox5g root with the VideoCore toolchain set up:
#   python3 bcmfw/cfb/cfb_sim.py <flags> <check_ms> <click_ms> <frames>
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, 'tools', 'bcmre'))
import vc2cc as C     # noqa: E402
import vc2sim as S    # noqa: E402

CFLAGS = ['-std=gnu99', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
          '-fno-tree-loop-distribute-patterns']
COVERS, FB, STATS = 0x400000, 0x500000, 0x3F0000
CYC = 1.26      # silicon cycles per simulator instruction (render3d.md)


def call(sim, name, *args):
    return sim.call(name, *args, check_abi=True, max_steps=2_000_000_000,
                    regs={15: 0, 22: 0})


def main(argv):
    flags, check, click, frames = (int(x) for x in argv[:4])
    prog = C.build([os.path.join(HERE, 'cfb.c')], '-O2',
                   extra=CFLAGS + ['-I' + HERE], libs=C.DEFAULT_LIBS,
                   no_float=True, conservative=True)
    sim = S.Sim()
    C.load_into_sim(prog, sim)
    call(sim, 'cfb_init', COVERS, 22, 176, 12, 0)
    call(sim, 'cfb_paint_static', FB)

    def check_frame(ms, clk):
        call(sim, 'cfb_rest', 500)
        t = 0
        while clk and t <= ms:
            call(sim, 'cfb_click', 1 + t * 1000)
            t += clk
        s0 = sim.steps
        call(sim, 'cfb_frame', 1 + ms * 1000, FB, flags, STATS)
        return sim.steps - s0

    check_frame(0, 0)
    print('crc0 %08x' % call(sim, 'cfb_crc', FB))
    check_frame(check, click)
    print('crc1 %08x' % call(sim, 'cfb_crc', FB))

    call(sim, 'cfb_rest', 500)
    nxt, total, worst = 0, 0, 0
    for n in range(frames):
        now = 1 + n * 33333
        while click and now >= nxt:
            call(sim, 'cfb_click', nxt + 1)
            nxt += click * 1000
        s0 = sim.steps
        call(sim, 'cfb_frame', now, FB, flags, STATS)
        steps = sim.steps - s0
        px, slides = struct.unpack('<2I', sim.mem.read(STATS, 8))
        total += steps
        worst = max(worst, steps)
        print('frame %d px %u slides %u: %.2f M instr, %.1f ms at 150 MHz, '
              '%.1f at 27' % (n, px, slides, steps / 1e6,
                              steps * CYC / 150e3, steps * CYC / 27e3),
              flush=True)
    if frames:
        avg = total / frames
        print('average %.2f M instr: %.1f ms at 150 MHz, %.1f at 27; '
              'worst %.1f / %.1f' % (avg / 1e6, avg * CYC / 150e3,
                                     avg * CYC / 27e3, worst * CYC / 150e3,
                                     worst * CYC / 27e3))


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

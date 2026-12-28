#!/usr/bin/env python3
# GNU General Public License (version 2+)
#
# Adds the carousel bench to a ProkBox5g bcmfw/ tree (commit d8685854):
# the BCMFW_CFB flag, its layout and parameter block in config.h, CMD_CFB
# in bcmfw.h and main.c, the panel blit in lcd.c, and the sources and
# layout check in build.py. Run from the tree's root, once.
import sys


def edit(path, old, new, count=1):
    s = open(path).read()
    if s.count(old) != count:
        sys.exit('hooks.py: %s: expected %d of %r, found %d'
                 % (path, count, old, s.count(old)))
    open(path, 'w').write(s.replace(old, new))


CONFIG = """
/* ---- PodBox's carousel bench (BCMFW_CFB, bcmfw/cfb): the carousel's 3D
 * view drawn here over generated covers, each frame to the panel by DMA
 * while the next renders.  Implies BCMFW_LCD_DMA. */
#ifndef BCMFW_CFB
#define BCMFW_CFB            0
#endif
#if BCMFW_CFB
#undef BCMFW_LCD_DMA
#define BCMFW_LCD_DMA        1
#define BCMFW_CFB_COVERS     0x010000    /* 20 slots of 32,772, to 0xB0050 */
#define BCMFW_CFB_OVL        0x0B4000    /* an overlay strip, 320x48, to 0xBB800 */
#define BCMFW_CFB_FB2        0x108000    /* the second frame, to 0x12D800 */
#define BCMFW_CFB_PARAM      0x106000    /* the parameter block (words): */
#define BCMFW_CFB_P_OP       0           /*   host: BCMFW_CFB_MAGIC | RUN */
#define BCMFW_CFB_P_MS       1           /*   host: how long to run */
#define BCMFW_CFB_P_CHECK_MS 2           /*   host: the scroll's check frame */
#define BCMFW_CFB_P_CLICK_MS 3           /*   host: ms between wheel clicks */
#define BCMFW_CFB_P_FLAGS    4           /*   host: CFB_AA, CFB_HALF */
#define BCMFW_CFB_P_SYNC     5           /*   host: 0 flat out; n: each frame
                                            on the panel's n-th tearing edge */
#define BCMFW_CFB_P_GEOM     6           /*   host: first row << 16 | rows << 8
                                            | reflection (first run only) */
#define BCMFW_CFB_P_STATE    7           /*   image: BCMFW_CFB_ST_* (this and
                                            every word after it cleared first) */
#define BCMFW_CFB_P_FRAMES   8           /*   image: frames shown */
#define BCMFW_CFB_P_US       9           /*   image: the run, 1 MHz */
#define BCMFW_CFB_P_RENDER   10          /*   image: rendering, summed */
#define BCMFW_CFB_P_MAX      11          /*   image: the slowest render */
#define BCMFW_CFB_P_MIN      12          /*   image: the fastest */
#define BCMFW_CFB_P_WAIT     13          /*   image: waiting for the DMA */
#define BCMFW_CFB_P_IDLE     14          /*   image: waiting for tearing edges */
#define BCMFW_CFB_P_LATE     15          /*   image: frames past their edge */
#define BCMFW_CFB_P_PIXELS   16          /*   image: cover pixels, summed */
#define BCMFW_CFB_P_SLIDES   17          /*   image: slides drawn, summed */
#define BCMFW_CFB_P_CRC0     18          /*   image: the rest frame's checksum */
#define BCMFW_CFB_P_CRC1     19          /*   image: the check frame's */
#define BCMFW_CFB_P_INIT     20          /*   image: covers and checks, us */
#define BCMFW_CFB_P_TE_PERIOD 21         /*   image: tearing edges apart, us */
#define BCMFW_CFB_P_CLICKS   22          /*   image: clicks taken */
#define BCMFW_CFB_P_BAND     23          /*   image: band row << 16 | rows */
#define BCMFW_CFB_P_MIDDLE   24          /*   image: the album nearest the middle */
#define BCMFW_CFB_P_OVL      25          /*   host: seq << 16 | row << 8 | rows of
                                            BCMFW_CFB_OVL to show */
#define BCMFW_CFB_P_OVL_DONE 26          /*   image: the last seq shown */
#define BCMFW_CFB_P_OVLS     27          /*   image: overlays shown */
#define BCMFW_CFB_P_COLOUR   28          /*   host: the live frames' colour mode,
                                            cfb.h CFB_COLOUR_* */
#define BCMFW_CFB_P_N        29
#define BCMFW_CFB_SCENE      0x106100    /* the live frame's struct pf_scene */
#define BCMFW_CFB_MAGIC      0x43460000  /* "CF" << 16 */
#define BCMFW_CFB_RUN        1
#define BCMFW_CFB_LIVE_BEGIN 2           /* P_STATE := the scene's magic */
#define BCMFW_CFB_LIVE_FRAME 3           /* the scene, P_GEOM the viewport's row */
#define BCMFW_CFB_LIVE_MOTION 4          /* the motion in BCMFW_CFB_SCENE, drawn
                                            by cfb_live_tick() until it lands */
#define BCMFW_CFB_ST_DONE    0x43460002
#define BCMFW_CFB_ST_BAD     0x434600EE
#endif
"""

LAYOUT = """    if config_value('BCMFW_CFB', defines):
        cfb = [('cfb covers', config_value('BCMFW_CFB_COVERS', defines), 20 * (4 + 128 * 128 * 2)),
               ('cfb overlay', config_value('BCMFW_CFB_OVL', defines), 320 * 48 * 2),
               ('cfb parameters', config_value('BCMFW_CFB_PARAM', defines),
                4 * config_value('BCMFW_CFB_P_N', defines)),
               ('cfb scene', config_value('BCMFW_CFB_SCENE', defines), 0x400),
               ('cfb second frame', config_value('BCMFW_CFB_FB2', defines), 320 * 240 * 2),
               ('the framebuffer', fb, 320 * 240 * 2),
               ('image+bss', 0, e['bss']),
               ('the stack', stack_top - stack_size, stack_size)]
        for i, (a, lo, n) in enumerate(cfb):
            if lo + n > config_value('BCMFW_SRAM_SIZE', defines):
                errors.append('%s runs past SRAM' % a)
            for b, lo2, n2 in cfb[i + 1:]:
                if lo < lo2 + n2 and lo2 < lo + n:
                    errors.append('%s (0x%x-0x%x) overlaps %s (0x%x-0x%x)' % (
                        a, lo, lo + n, b, lo2, lo2 + n2))
"""

R3D_END = "#define BCMFW_R3D_ST_BAD     0x334400EE  /* refused: bad op or scene */\n#endif\n"
edit('bcmfw/config.h', R3D_END, R3D_END + CONFIG)
edit('bcmfw/bcmfw.h', "#define CMD_R3D             0x44\n",
     "#define CMD_R3D             0x44\n\n"
     "/* PodBox (BCMFW_CFB images only): one run of the carousel bench as\n"
     " * BCMFW_CFB_PARAM asks */\n#define CMD_CFB             0x45\n")
edit('bcmfw/bcmfw.h', "void r3d_command(void);\n",
     "void r3d_command(void);\n/* BCMFW_CFB builds (cfb/cfb_cmd.c): CMD_CFB's run, and "
     "the live\n * motion's next frame, from the main loop */\n"
     "void cfb_command(void);\nvoid cfb_live_tick(void);\n")
edit('bcmfw/main.c',
     "        jobs_tick();            /* a BCM-timed animation's next frame */\n#endif\n",
     "        jobs_tick();            /* a BCM-timed animation's next frame */\n#endif\n"
     "#if BCMFW_CFB\n        cfb_live_tick();        /* the live carousel's motion */\n#endif\n")
edit('bcmfw/main.c', "#if BCMFW_DRIFT\n    case CMD_DRIFT:",
     "#if BCMFW_CFB\n    case CMD_CFB:\n        cfb_command();\n        break;\n#endif\n"
     "#if BCMFW_DRIFT\n    case CMD_DRIFT:")
# The warm start (a GO word in 0x13C written by the host after the upload:
# the panel is on, so no reset pulse and no power-on script) in the bench's
# image as well, where the host keeps the panel awake through a power cut
edit('bcmfw/lcd.c',
     "#if BCMFW_HOSTPROTO\n/* The warm swap: the second timing word",
     "#if BCMFW_HOSTPROTO || BCMFW_CFB\n/* The warm swap: the second timing word")
edit('bcmfw/main.c',
     "#if BCMFW_HOSTPROTO\n    {\n        /* a warm swap's start (HP_OP_PARK)",
     "#if BCMFW_HOSTPROTO || BCMFW_CFB\n    {\n        /* a warm swap's start (HP_OP_PARK)")
edit('bcmfw/lcd.c', "#if BCMFW_VIDEO || BCMFW_R3D || BCMFW_JOBS\n",
     "#if BCMFW_VIDEO || BCMFW_R3D || BCMFW_JOBS || BCMFW_CFB\n", 2)
edit('bcmfw/build.py',
     "R3D_SOURCES = ['r3d/r3d.c', 'r3d/r3d_scene.c', 'r3d/r3d_cmd.c']\n",
     "R3D_SOURCES = ['r3d/r3d.c', 'r3d/r3d_scene.c', 'r3d/r3d_cmd.c']\n"
     "# BCMFW_CFB builds (PodBox's carousel bench)\n"
     "CFB_SOURCES = ['cfb/cfb.c', 'cfb/cfb_cmd.c']\n")
edit('bcmfw/build.py',
     "        extra += ['-I' + os.path.join(HERE, 'r3d')]\n    inputs =",
     "        extra += ['-I' + os.path.join(HERE, 'r3d')]\n"
     "    if config_value('BCMFW_CFB', defines):\n"
     "        sources += CFB_SOURCES\n"
     "        extra += ['-I' + os.path.join(HERE, 'cfb')]\n    inputs =")
edit('bcmfw/build.py',
     "    if decode_on(defines) or viz_on(defines):\n        # the display-only image's layout",
     LAYOUT + "    if decode_on(defines) or viz_on(defines):\n"
     "        # the display-only image's layout")

# soundscan -- the sound index, built on a desktop against a mounted player.
#
# Not driven by tools/configure. It needs no target and no cross-compiler:
# what it does need is a simulator build, because that is where the host
# codecs come from and where autoconf.h comes from. Build one first:
#
#     ./build-sim.sh h2 win        (or h2, for a native simulator)
#     make -C tools/soundscan win  (or make, to match)
#
# One build serves every player. It is built for the H2, whose codecs
# are a superset of the others'; the index it writes is the same on
# every player.
#
# The include list and the two defines below are the simulator's own. They are
# not decoration: SIMULATOR decides the layout of struct codec_api, and the
# codecs this loads were compiled with it set. Change either and every call a
# codec makes into the tool lands on the wrong function pointer.
#
# The Windows link is -static for the same reason. The simulator links that
# way, so the codecs were built and are tested against a host with a static
# CRT; loading one of them into a dynamically linked host gives "R6031 -
# attempt to initialize the CRT more than once" partway through a library, on
# whichever codec happens to be loaded first.

ROOT   := ../..
APPS   := $(ROOT)/apps-ipod
FIRM   := $(ROOT)/firmware
RBC    := $(ROOT)/lib/rbcodec

SIMDIR ?= $(ROOT)/build-sim-erosqnative-win32
NATDIR ?= $(ROOT)/build-sim-erosqnative

CC     ?= gcc
WINCC  ?= x86_64-w64-mingw32-gcc

# The player is the simulator build's: its Makefile names the model and the
# target tree's include directories.
build_var = $(shell sed -n 's/^export $(1)=//p' $(BUILD)/Makefile 2>/dev/null)

DEFINES = -DSIMULATOR $(call build_var,TARGET) \
          -DTARGET_ID=$(call build_var,TARGET_ID)
# config.h sets UNICODE32 only from MEMORYSIZE, which only tools/configure
# passes. Without it a path holding a character past U+FFFF cannot be opened.
DEFINES += -DUNICODE32
# The player composes tags to NFC, so genres here must match its.
DEFINES += -DHAVE_UTF8_NORMALIZE

INCLUDES = -I. -I$(APPS)/sim/include -I$(BUILD) -I$(BUILD)/lang \
           $(subst $$(FIRMDIR),$(FIRM),$(call build_var,TARGET_INC)) \
           -I$(FIRM) -I$(FIRM)/export -I$(FIRM)/drivers -I$(FIRM)/include \
           -I$(FIRM)/kernel/include -I$(APPS)/api -I$(APPS) \
           -I$(RBC) -I$(RBC)/dsp -I$(RBC)/codecs -I$(RBC)/metadata \
           -I$(ROOT)/lib/fixedpoint

# Built through the files in tools/ that fit them to the player in hand
WRAPPED := $(RBC)/metadata/metadata.c $(RBC)/metadata/aac.c \
           $(RBC)/metadata/mp4.c $(FIRM)/common/pathfuncs.c

# The tool's own, the player's own, and the parts of the firmware that a
# hosted build of them needs.
SRC := soundscan.c lc.c stubs.c \
       $(ROOT)/tools/player_mount.c \
       $(ROOT)/tools/player_profile.c \
       $(APPS)/audio/codecs.c \
       $(APPS)/audio/track_decode.c \
       $(APPS)/audio/beat_hops.c \
       $(APPS)/audio/beat_track.c \
       $(APPS)/audio/beat_probe.c \
       $(APPS)/audio/chroma.c \
       $(APPS)/audio/spectrum_meter.c \
       $(APPS)/database/path_key.c \
       $(APPS)/database/db_spoken_names.c \
       $(APPS)/database/sound_index.c \
       $(ROOT)/lib/fixedpoint/fixedpoint.c \
       $(filter-out $(WRAPPED),$(wildcard $(RBC)/metadata/*.c)) \
       $(ROOT)/tools/metadata_tool.c \
       $(ROOT)/tools/aac_core.c \
       $(ROOT)/tools/aac_full.c \
       $(ROOT)/tools/mp4_core.c \
       $(ROOT)/tools/mp4_full.c \
       $(ROOT)/tools/filesystem_tool.c \
       $(ROOT)/tools/pathfuncs_tool.c \
       $(FIRM)/common/strlcpy.c \
       $(FIRM)/common/strmemccpy.c \
       $(FIRM)/common/strcasestr.c \
       $(FIRM)/common/unicode.c \
       $(FIRM)/common/nfc.c \
       $(FIRM)/common/crc32.c \
       $(FIRM)/common/itoa_buf.c \

OSFILE_UNIX := $(FIRM)/target/hosted/filesystem-unix.c
OSFILE_WIN  := $(FIRM)/target/hosted/filesystem-win32.c

# Warnings that belong to the host's libc rather than to the code: it marks
# write() and ftruncate() warn_unused_result, and the places sound_index.c
# ignores them are ignoring them deliberately -- see the comments there.
# The other three are tools/configure's for a Windows simulator, which the
# shared firmware and codec sources are written to; without them those sources
# raise a hundred and more warnings. mingw's printf does not know %zd.
WARN := -Wall -Wextra -Wno-unused-result -Wno-unused-parameter \
        -Wno-pointer-sign -Wno-override-init
WINWARN := $(WARN) -Wno-format

# Overridable so a crash can be looked at: make native OPT="-g -O0"
OPT  ?= -O2

# The tool bakes in the app layer's file paths and structure layouts and the
# simulator's autoconf.h, so a change to any of these headers must rebuild it.
DEPS := $(wildcard *.h $(APPS)/*.h $(APPS)/*/*.h $(APPS)/sim/include/*.h \
                   $(RBC)/*.h $(RBC)/*/*.h $(FIRM)/export/*.h \
                   $(FIRM)/include/*.h) Makefile
DEPS += $(ROOT)/tools/player_profile.h $(WRAPPED) \
        $(ROOT)/tools/player_mount.h \
        $(ROOT)/uisimulator/common/filesystem-sim.c

all: native

native: soundscan
win: soundscan.exe

soundscan: BUILD := $(NATDIR)
soundscan: $(SRC) $(OSFILE_UNIX) $(DEPS) $(wildcard $(NATDIR)/autoconf.h)
	@test -f $(NATDIR)/autoconf.h || \
	  (echo "No simulator build at $(NATDIR) -- run ./build-sim.sh h2"; false)
	$(CC) $(OPT) -std=gnu11 $(WARN) $(DEFINES) $(INCLUDES) \
	      -o soundscan $(SRC) $(OSFILE_UNIX) -lm -ldl

soundscan.exe: BUILD := $(SIMDIR)
soundscan.exe: $(SRC) $(OSFILE_WIN) $(DEPS) $(wildcard $(SIMDIR)/autoconf.h)
	@test -f $(SIMDIR)/autoconf.h || \
	  (echo "No simulator build at $(SIMDIR) -- run ./build-sim.sh h2 win"; false)
	$(WINCC) $(OPT) -std=gnu11 $(WINWARN) $(DEFINES) $(INCLUDES) \
	      -o soundscan.exe $(SRC) $(OSFILE_WIN) -lm -static

# The tool loads the player's own codecs, built for the host by the simulator.
# They travel with it: the ones on the player are ARM objects for the device
# it is plugged into, which is the whole reason lc.c redirects the path.
package: win
	rm -rf dist
	mkdir -p dist/codecs
	cp soundscan.exe dist/
	cp $(SIMDIR)/simdisk/.rockbox/codecs/*.codec dist/codecs/
	@echo "dist/ holds soundscan.exe and $$(ls dist/codecs | wc -l) codecs"

clean:
	rm -rf soundscan soundscan.exe dist

.PHONY: all native win package clean

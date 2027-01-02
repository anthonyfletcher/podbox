# database_pb -- the player's database, brought up to date from a desktop.
#
# Not driven by tools/configure, and not upstream's tools/database: that one
# builds upstream's tagcache.c, whose files this firmware does not read. This
# one compiles apps-ipod's, as tools/soundscan does its analysis, against a
# simulator build's autoconf.h:
#
#     ./build-sim.sh 5g win          (or 5g, for a native simulator)
#     make -C tools/database_pb win  (or make, to match)
#
# That builds it for the Video. For another player, name that player's
# simulator: SIMDIR=../../build-sim-ipod4g-win32 (NATDIR for make).
#
# Only the .exe is for a player. The native build is for testing: its file
# times come out an hour off in summer, so every track looks changed.
#
# The defines are the simulator's own, so the structures it writes are laid
# out as the player's are. tagcache.c is built with DBTOOL, which gives it the
# one entry point the tool calls in place of the database thread.

ROOT   := ../..
APPS   := $(ROOT)/apps-ipod
FIRM   := $(ROOT)/firmware
RBC    := $(ROOT)/lib/rbcodec

include $(ROOT)/tools/podboxlib/podboxlib.make

SIMDIR ?= $(ROOT)/build-sim-ipodvideo-win32
NATDIR ?= $(ROOT)/build-sim-ipodvideo

CC     ?= gcc
WINCC  ?= x86_64-w64-mingw32-gcc

# The player is the simulator build's: its Makefile names the model and the
# target tree's include directories.
build_var = $(shell sed -n 's/^export $(1)=//p' $(BUILD)/Makefile 2>/dev/null)

DEFINES = -DSIMULATOR $(call build_var,TARGET) \
          -DTARGET_ID=$(call build_var,TARGET_ID) -DDBTOOL
# config.h sets UNICODE32 only from MEMORYSIZE, which only tools/configure
# passes. Without it a path holding a character past U+FFFF cannot be opened.
DEFINES += -DUNICODE32
# The player composes tags to NFC, so a database written here must too.
DEFINES += -DHAVE_UTF8_NORMALIZE

INCLUDES = -I. $(PB_INC) -I$(APPS)/sim/include -I$(BUILD) -I$(BUILD)/lang \
           $(subst $$(FIRMDIR),$(FIRM),$(call build_var,TARGET_INC)) \
           -I$(FIRM) -I$(FIRM)/export -I$(FIRM)/drivers -I$(FIRM)/include \
           -I$(FIRM)/kernel/include -I$(APPS)/api -I$(APPS) \
           -I$(RBC) -I$(RBC)/dsp -I$(RBC)/codecs -I$(RBC)/metadata \
           -I$(ROOT)/lib/fixedpoint

# The tool's own, the player's database, and the parts of the firmware that a
# hosted build of it needs.
SRC := database_pb.c stubs.c \
       $(APPS)/database/tagcache.c \
       $(APPS)/metadata/art_name.c \
       $(APPS)/database/libfile.c \
       $(APPS)/database/path_key.c \
       $(APPS)/database/db_spoken.c \
       $(APPS)/database/db_spoken_names.c \
       $(APPS)/database/db_names.c \
       $(APPS)/database/db_featured_parse.c \
       $(APPS)/database/db_episode.c \
       $(APPS)/database/unreadable.c \
       $(APPS)/system/collate.c \
       $(APPS)/system/strutil.c \
       $(FIRM)/buflib_mempool.c \
       $(ROOT)/lib/fixedpoint/fixedpoint.c \
       $(wildcard $(RBC)/metadata/*.c) \
       $(ROOT)/uisimulator/common/filesystem-sim.c \
       $(FIRM)/common/strlcpy.c \
       $(FIRM)/common/strmemccpy.c \
       $(FIRM)/common/strcasestr.c \
       $(FIRM)/common/unicode.c \
       $(FIRM)/common/nfc.c \
       $(FIRM)/common/crc32.c \
       $(FIRM)/common/itoa_buf.c \

OSFILE_UNIX := $(FIRM)/target/hosted/filesystem-unix.c
OSFILE_WIN  := $(FIRM)/target/hosted/filesystem-win32.c

# The -Wno- flags past the first two are tools/configure's for a Windows
# simulator, which the shared firmware and metadata sources are written to;
# without them those sources raise a hundred and more warnings. mingw's printf
# does not know %zd.
WARN := -Wall -Wextra -Wno-unused-result -Wno-unused-parameter \
        -Wno-pointer-sign -Wno-override-init
WINWARN := $(WARN) -Wno-format

OPT  ?= -O2

# strutil.c and the metadata readers each carry the same string_option(); on
# the player the readers are an archive, here they are linked whole.
LDFLAGS := -Wl,--allow-multiple-definition

DEPS := $(wildcard *.h $(APPS)/*.h $(APPS)/*/*.h $(APPS)/sim/include/*.h \
                   $(RBC)/*.h $(RBC)/*/*.h $(FIRM)/export/*.h \
                   $(FIRM)/include/*.h) Makefile

all: native

native: database_pb
win: database_pb.exe

database_pb: BUILD := $(NATDIR)
database_pb: $(SRC) $(PB_SRC) $(PATHFUNCS) $(OSFILE_UNIX) $(DEPS) \
             $(PB_DEPS) $(wildcard $(NATDIR)/autoconf.h)
	@test -f $(NATDIR)/autoconf.h || \
	  (echo "No simulator build at $(NATDIR) -- run ./build-sim.sh 5g"; false)
	$(CC) $(OPT) -std=gnu11 $(WARN) $(DEFINES) $(INCLUDES) \
	      $(PATHFUNCS_RENAME) -c $(PATHFUNCS) -o pathfuncs.o
	$(CC) $(OPT) -std=gnu11 $(WARN) $(DEFINES) $(INCLUDES) \
	      -o database_pb $(SRC) $(PB_SRC) pathfuncs.o $(OSFILE_UNIX) -lm \
	      $(LDFLAGS)

database_pb.exe: BUILD := $(SIMDIR)
database_pb.exe: $(SRC) $(PB_SRC) $(PATHFUNCS) $(OSFILE_WIN) $(DEPS) \
                 $(PB_DEPS) $(wildcard $(SIMDIR)/autoconf.h)
	@test -f $(SIMDIR)/autoconf.h || \
	  (echo "No simulator build at $(SIMDIR) -- run ./build-sim.sh 5g win"; false)
	$(WINCC) $(OPT) -std=gnu11 $(WINWARN) $(DEFINES) $(INCLUDES) \
	      $(PATHFUNCS_RENAME) -c $(PATHFUNCS) -o pathfuncs-win.o
	$(WINCC) $(OPT) -std=gnu11 $(WINWARN) $(DEFINES) $(INCLUDES) \
	      -o database_pb.exe $(SRC) $(PB_SRC) pathfuncs-win.o $(OSFILE_WIN) \
	      -lm -static $(LDFLAGS)

clean:
	rm -f database_pb database_pb.exe pathfuncs.o pathfuncs-win.o

.PHONY: all native win clean

# The player a desktop tool works on, chosen at run time (pb_player.h).
# Included by tools/database_pb and tools/artcache_pb after ROOT and FIRM.
#
# pathfuncs.c is compiled on its own, with get_volume_name() and
# make_volume_root() renamed, so pb_volume.c's take their place. It must be
# left out of the tool's SRC, which is compiled in one command with no
# per-file defines.

PB_DIR := $(ROOT)/tools/podboxlib
PB_INC := -I$(PB_DIR)
PB_SRC := $(PB_DIR)/pb_player.c $(PB_DIR)/pb_volume.c $(PB_DIR)/pb_stop.c
PB_DEPS := $(wildcard $(PB_DIR)/*.h) $(PB_DIR)/podboxlib.make

PATHFUNCS := $(FIRM)/common/pathfuncs.c
PATHFUNCS_RENAME := -Dget_volume_name=pb_fw_get_volume_name \
                    -Dmake_volume_root=pb_fw_make_volume_root

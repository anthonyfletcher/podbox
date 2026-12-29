#             __________               __   ___.
#   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
#   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
#   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
#   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
#                     \/            \/     \/    \/            \/

# The MPEG-4 Part 2 Simple Profile decoder, as a library: a build links
# it only when something calls it

MP4VLIB := $(BUILDDIR)/lib/libmp4v.a
MP4VLIB_DIR := $(ROOTDIR)/lib/mp4v
MP4VLIB_SRC := $(MP4VLIB_DIR)/mp4v.c $(MP4VLIB_DIR)/mp4v_idct.c \
               $(MP4VLIB_DIR)/mp4v_idct4.c $(MP4VLIB_DIR)/mp4v_arm.S \
               $(MP4VLIB_DIR)/mp4v_tables.c
MP4VLIB_OBJ := $(call c2obj, $(MP4VLIB_SRC))

INCLUDES += -I$(MP4VLIB_DIR)
OTHER_SRC += $(MP4VLIB_SRC)

CORE_LIBS += $(MP4VLIB)

MP4VLIB_FLAGS := $(filter-out -Os, $(CFLAGS)) -O2 $(SHARED_CFLAGS)

ifneq ($(findstring sdl-sim, $(APP_TYPE)), sdl-sim)
    MP4VLIB_FLAGS += -ffunction-sections -fdata-sections
endif

$(BUILDDIR)/lib/mp4v/%.o: $(MP4VLIB_DIR)/%.c
	$(SILENT)mkdir -p $(dir $@)
	$(call PRINTS,CC $(subst $(ROOTDIR)/,,$<))$(CC) \
		$(MP4VLIB_FLAGS) -c $< -o $@

$(MP4VLIB): $(MP4VLIB_OBJ)
	$(SILENT)$(shell rm -f $@)
	$(call PRINTS,AR $(@F))$(AR) rcs $@ $^ >/dev/null

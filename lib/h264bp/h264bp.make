#             __________               __   ___.
#   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
#   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
#   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
#   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
#                     \/            \/     \/    \/            \/

# ProkBox5g's H.264 Baseline decoder in portable C, as a library: a build
# links it only when something calls it

H264BPLIB := $(BUILDDIR)/lib/libh264bp.a
H264BPLIB_DIR := $(ROOTDIR)/lib/h264bp
H264BPLIB_SRC := $(addprefix $(H264BPLIB_DIR)/, h264.c ps.c slice.c mb.c \
                 cavlc.c mvpred.c intra.c idct.c mc.c inter.c deblock.c \
                 tables.c vlc_tables.c)
H264BPLIB_OBJ := $(call c2obj, $(H264BPLIB_SRC))

INCLUDES += -I$(H264BPLIB_DIR)
OTHER_SRC += $(H264BPLIB_SRC)

CORE_LIBS += $(H264BPLIB)

H264BPLIB_FLAGS := $(filter-out -Os -Wstrict-prototypes, $(CFLAGS)) -O2 \
                   -Wno-unused-parameter $(SHARED_CFLAGS)

ifneq ($(findstring sdl-sim, $(APP_TYPE)), sdl-sim)
    H264BPLIB_FLAGS += -ffunction-sections -fdata-sections
endif

$(BUILDDIR)/lib/h264bp/%.o: $(H264BPLIB_DIR)/%.c
	$(SILENT)mkdir -p $(dir $@)
	$(call PRINTS,CC $(subst $(ROOTDIR)/,,$<))$(CC) \
		$(H264BPLIB_FLAGS) -c $< -o $@

$(H264BPLIB): $(H264BPLIB_OBJ)
	$(SILENT)$(shell rm -f $@)
	$(call PRINTS,AR $(@F))$(AR) rcs $@ $^ >/dev/null

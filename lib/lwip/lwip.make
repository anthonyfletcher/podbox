#             __________               __   ___.
#   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
#   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
#   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
#   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
#                     \/            \/     \/    \/            \/

# lwIP, the TCP/IP stack behind the USB network link, as a library: a build
# links it only when something calls it

LWIPLIB := $(BUILDDIR)/lib/liblwip.a
LWIPLIB_DIR := $(ROOTDIR)/lib/lwip
LWIPLIB_SRC := $(addprefix $(LWIPLIB_DIR)/src/core/, \
                 def.c inet_chksum.c init.c ip.c mem.c memp.c netif.c \
                 pbuf.c stats.c tcp.c tcp_in.c tcp_out.c timeouts.c udp.c) \
               $(addprefix $(LWIPLIB_DIR)/src/core/ipv4/, \
                 etharp.c icmp.c ip4.c ip4_addr.c ip4_frag.c) \
               $(LWIPLIB_DIR)/src/netif/ethernet.c \
               $(LWIPLIB_DIR)/port/arm_chksum.c
LWIPLIB_OBJ := $(call c2obj, $(LWIPLIB_SRC))

INCLUDES += -I$(LWIPLIB_DIR)/src/include -I$(LWIPLIB_DIR)/port
OTHER_SRC += $(LWIPLIB_SRC)

CORE_LIBS += $(LWIPLIB)

# Upstream's source as it is: its unused parameters are not ours to fix
LWIPLIB_FLAGS := $(CFLAGS) -Wno-unused-parameter

$(BUILDDIR)/lib/lwip/%.o: $(LWIPLIB_DIR)/%.c
	$(SILENT)mkdir -p $(dir $@)
	$(call PRINTS,CC $(subst $(ROOTDIR)/,,$<))$(CC) \
		$(LWIPLIB_FLAGS) -c $< -o $@

$(LWIPLIB): $(LWIPLIB_OBJ)
	$(SILENT)$(shell rm -f $@)
	$(call PRINTS,AR $(@F))$(AR) rcs $@ $^ >/dev/null

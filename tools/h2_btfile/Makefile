# h2_btfile -- the HiFi Walker H2's Bluetooth file, taken from a dump of its
# flash. Plain C with no tree dependencies:
#
#     make -C tools/h2_btfile win    (h2_btfile.exe, which the H2's zip ships)
#     make -C tools/h2_btfile        (native, for testing)

CC    ?= gcc
WINCC ?= x86_64-w64-mingw32-gcc
CFLAGS = -O2 -W -Wall -Wextra -std=gnu11

h2_btfile: h2_btfile.c
	$(CC) $(CFLAGS) -o $@ $<

win: h2_btfile.exe

h2_btfile.exe: h2_btfile.c
	$(WINCC) $(CFLAGS) -static -s -o $@ $<

clean:
	rm -f h2_btfile h2_btfile.exe

.PHONY: win clean

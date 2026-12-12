/***************************************************************************
 * Original code from BlackIsBlack/rockbox-h2-bluetooth
 * was: apps/bluetooth/bt.h
 * Copyright (C) 2026 Cameron, Skye Green
 * GNU General Public License (version 2+)
 *
 * Interface to bt.c.
 ****************************************************************************/

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

bool bt_scan(void);
void bt_init(void);           /* from main init: "Enable on Startup" */
bool bt_is_enabled(void);
void bt_disable(void);
void bt_power_setting_changed(bool on); /* setting "bluetooth" */
int bt_forget_devices(void);  /* menu: Forget Devices */
/* 0 = off, 1 = on, 2 = connected, 3 = streaming, 4 = searching (%Bt) */
int bt_get_status_level(void);
/* connected headphones' battery 0-100, -1 if unknown */
int bt_get_battery(void);
/* The codec streaming, for Signal Path */
const char *bt_codec_name(void);
/* The connected device sets the volume (AVRCP absolute volume) */
bool bt_volume_on_device(void);
bool bt_heap_info(void);
size_t bt_read_pcm(uint8_t *buf, size_t len);
/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 * $Id$
 *
 * Copyright (C) 2026 Skye Green
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 *
 ****************************************************************************/

#ifndef BT_HCI_H
#define BT_HCI_H

#include <stdbool.h>

// Enables and registers the HCI driver for the target.
// Can spawn up to one thread for this. Returns false if the controller
// could not be brought up (nothing is left running then).
// capture: write an HCI packet capture (debug logging).
bool bt_hci_enable(bool capture);

// After bt_hci_enable() fails: the step it stopped at, for the log, or NULL.
const char *bt_hci_failed_step(void);

// Disables the HCI driver for the target.
// If bt_hci_enable spawned any threads, they must exit now.
// Guaranteed to be called after Bluedroid deinit.
void bt_hci_disable(void);

// Closes the HCI packet capture after `packets` more packets (0 = now).
// Safe to call repeatedly.
void bt_hci_log_stop_after(int packets);

#endif

/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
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
#ifndef ATA_WAKE_TEST_H
#define ATA_WAKE_TEST_H

/* The storage wake test's side of the ATA driver (drivers/ata.c): the disk
 * powered off and on again as the driver does after idle, one cycle at a
 * time, so a wake that fails can be counted and its step seen. */

/* The wait between powering the disk on and resetting it: HZ/4 unless the
 * test changes it, which lasts until a reboot. */
long ata_wake_settle(void);
void ata_set_wake_settle(long ticks);

/* How many power-ups the last wake took: flash still busy 3 s after its
 * reset has its power cut and is tried again, up to eight times. */
int ata_wake_last_tries(void);

/* The disk put to sleep, its power cut for off_ticks, then powered on, and
 * on a failure powered off and on again up to `retries` times, all under the
 * driver's lock. Returns the first power-on's code, 0 for a good wake: -1
 * the hard reset, -5 the first IDENTIFY, -60 - n set_features(), -3 the
 * multiple mode, -2 the second IDENTIFY, -4 the security freeze. *us is how
 * long that power-on took; *tries the retries a failure needed, or
 * retries + 1 if none brought it back, which leaves the disk off. */
int ata_wake_test_cycle(long off_ticks, int retries, long *us, int *tries);

#endif /* ATA_WAKE_TEST_H */

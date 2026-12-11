/*
 *  minute - a port of the "mini" IOS replacement for the Wii U.
 *
 *  USB mass storage block device (U-Boot USB stack, source/usb/).
 *
 *  This code is licensed to you under the terms of the GNU GPL, version 2;
 *  see file COPYING or http://www.gnu.org/licenses/old-licenses/gpl-2.0.txt
 */

#ifndef __USBSTORAGE_H__
#define __USBSTORAGE_H__

#include "types.h"

#define USBSTOR_SECTOR_SIZE 512

/* Bring up the EHCI controllers and pick the first usable mass storage
 * device. Takes a few seconds when devices are attached. 0 on success. */
int usbstor_init(void);
bool usbstor_present(void);

/* non-zero while a USB transfer is in progress; the stack is not reentrant,
 * so deferred work that touches storage must wait (see sdcard_is_busy) */
int usbstor_busy(void);

/* buf must be 32 byte aligned and in DMA-able memory (MEM2) */
int usbstor_read(u32 lba, u32 count, void *buf);
int usbstor_write(u32 lba, u32 count, const void *buf);

u32 usbstor_num_sectors(void);
u32 usbstor_sector_size(void);

/* Stop and reset all EHCI controllers, e.g. before booting IOSU. */
void usbstor_exit(void);

#endif /* __USBSTORAGE_H__ */

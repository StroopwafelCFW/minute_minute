# USB storage in the isfshax stage2: what is left to do

Status: **not done on purpose.** The USB stack (`source/usb/`, see `usb-support.md`) is
only enabled in the main minute build (`Makefile`, `-DMINUTE_USB_STORAGE`). Roll that out
and get it tested on hardware first. Only then touch the superblock, because a broken
stage2 in the superblock is much harder to recover from than a broken `fw.img`.

## Space check (measured 2026-11-01)

isfshax.py places stage2ldr, the stripped stage2 ELF, the repair data and stage1 in the
superblock FST area. That area is 6143 × 0x20 = 196,576 B, minus ~110 fake FST entries.

| build | stage2ldr + stage2-strip.elf | free FST space |
|---|---|---|
| current isfshax | 117,568 B | ~71.6 KB |
| with USB stack (scratch build, `-Wno-format`) | 142,144 B | ~46.2 KB |

- The USB stack adds about 25 KB of text.
- `isfshax.py` accepted both payloads. With USB, stage1 moved from FST offset 0x2258c to
  0x1c26c, still far above the end of the fake entries at ~0x10dcc.
- RAM is not a concern: the stage2 links into MEM2 (`stub.ld`), like main minute.
- Plain boot1 (`Makefile.boot1`, `stub_boot1.ld`, code in the 64 KB SRAM) is a different
  story and stays out of scope.

## Changes needed

1. **Make the USB code build with `-Wall -Werror`** (`Makefile.isfshax` uses both).
   - The U-Boot printf/debug calls pass `u32`/`uint32_t` (which is `long` with this
     toolchain) to `%x`: about a dozen sites in `source/usb/ehci-hcd.c`, plus a few in
     `source/usb/usbh_storage.c` (`%lx` with `uintptr_t`, `%x` with `u32`).
   - Fix the format strings or casts properly. Avoid `-Wno-format`, which was only used
     for the size measurement.
   - Re-check with `-Wall -Wextra` that nothing else turns up (the empty `if` body in
     `usbh_core.c` from `#define usb_reset_root_port(dev)` is a `-Wextra` warning only).

2. **`Makefile.isfshax`**
   - Add `source/usb` to `SOURCES`.
   - Add `-DMINUTE_USB_STORAGE` to `CFLAGS`.

3. **`source/sdcard.c`: guard the USB remount in `sdcard_attach()` with `#ifndef MINUTE_BOOT1`.**
   - The isfshax build defines `MINUTE_BOOT1` and does not use `ELM_Mount()`.
     `load_fw_from_sd_fat()` mounts with its own `static FATFS` through `f_mount()`.
   - Without the guard, an SD removal would let `ELM_Mount()` take over the volume behind
     that `FATFS`.
   - The `usbstor_busy()` check in `sdcard_is_busy()` is fine for both builds.

4. **`source/main.c`, `load_fw_from_sd()` (`MINUTE_BOOT1` part, shared by isfshax)**
   - Probe USB **once**, outside the 5x retry loop. Each probe without devices costs
     ~1.1 s per EHCI (~3.5 s total), so probing inside the loop would cost 5 × that on a
     boot without an SD card.
   - Sketch:

     ```c
     static u32 load_fw_from_sd(){
         u32 vector = 0;
         for(int i = 0; !vector && i<5; i++) { ... unchanged SD attempts ... }
     #ifdef MINUTE_USB_STORAGE
         if(!vector && sdcard_check_card() == SDMMC_NO_CARD){
             printf("No SD card, trying USB storage...\n");
             if(!usbstor_init() && load_fw_from_sd_fat())
                 vector = ancast_iop_load_from_memory((void*)ALL_PURPOSE_TMP_BUF);
             usbstor_exit();   // reset the EHCIs before minute/IOSU take over
         }
     #endif
         printf("Shutting down SD card...\n");
         sdcard_exit();
         return vector;
     }
     ```

   - `load_fw_from_sd_fat()` needs no change. `f_mount()` → `disk_initialize()` picks the
     USB backend when no SD card is present and `usbstor_present()` is true.
     - Note: its `f_mount` failure path calls `sdcard_init()` and retries. That is harmless
       for USB, but worth knowing when reading logs.
   - Keep `ancast_iop_load_from_raw_sector(0x80)` SD-only. Do not call it after the USB attempt.
   - `use_minute_img` is set by `load_fw_from_sd_fat()` as before. Check that the main
     minute build does not assume `minute_on_sd` when the image came from USB (see the
     `ancast.c:948` note in `usb-support.md`; that line is still SD/SLC only).

5. **Preconditions at that point in the stage2** (true today, keep it that way)
   - `usb_init()` (USB PLL) runs before `load_fw_from_sd()` unless power was held
     (`force_fallback`).
     - When it was skipped, the USB probe should be skipped too, or `usb_init()` called first.
       Decide which; holding power exists as a "safe mode", so skipping is the conservative choice.
   - `irq_initialize()` runs only in the non-fallback path (main.c ~481/520). The USB stack
     does not need IRQs, but the `irq_deferred_poll()` call in `usbstor_end()` assumes the
     deferred-work tables exist. That is fine (they are static), but verify on hardware.
   - All USB DMA buffers (heap, stack, `.bss`) are in MEM2, which the EHCI can reach. Do
     not move the stage2 stack or heap into SRAM.

6. **Boot handoff**
   - `usbstor_exit()` must run before jumping to the loaded `fw.img`. It is in the sketch
     above, right after the USB load attempt. The loaded minute then does its own USB
     bring-up if it needs one.

7. **Optional, only if space gets tight later**
   - Drop the CB/CBI transports in `usbh_storage.c` (USB floppies; most of
     `usb_stor_CB_*`, `usb_stor_CBI_get_status`, `us_one_transfer`).
   - Drop the interrupt-queue code in `ehci-hcd.c` (`_ehci_create_int_queue` and friends;
     only needed by CBI).
   - Drop `usb_string()`. The strings are only printed.
   - Expect a few KB from each.

## Test plan before rolling out a new superblock

1. Hardware-verify the main-minute USB support first (see "Verification" in `usb-support.md`).
2. Build `superblock.img` and check the `isfshax.py` output offsets (stage1 offset must stay
   well above the fake FST entries, ~0x10dcc).
3. Test on a console that has a working recovery path (e.g. a NAND backup and a hardware
   flasher, or UDPIH plus a known-good superblock):
   - SD present → unchanged behaviour, no USB probe in the log.
   - No SD, FAT32 USB stick with `fw.img` → boots from USB.
   - No SD, no USB → falls through to SLC (`slc:/sys/hax/minute.img`) as today, about 3.5 s later.
   - Power held (`force_fallback`) → no USB probe.
   - After booting IOSU: USB ports still work (EHCIs were reset on handoff).

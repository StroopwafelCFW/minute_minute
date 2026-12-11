# USB mass storage as SD fallback — assessment & plan

## Context
minute only uses SD for storage (`sdmc:`, FatFs R0.11a, `source/fatfs/diskio.c` calls `sdcard_*` directly).
The goal: if no SD card is present, use a USB Mass Storage device (BOT/SCSI) in its place, so that the
~64 hardcoded `sdmc:/...` paths keep working unchanged.

## What already exists (reuse)
- `source/usb.c`: `usb_init()` sets up the USB PLL and releases `LT_USBFRCRST`; `usb_init_2()` is a TODO stub. This is the right place to add controller bring-up.
- `source/latte.h`: `EHCI0/1/2_REG_BASE`, `OHCI0/1/10/20_REG_BASE`. MMIO range 0x0D0xxxxx is already mapped non-bufferable (`memory.c` `map_section(0x0D0, ...)`).
- `source/memory.h`: `dc_flushrange`, `dc_invalidaterange`, `ahb_flush_from(WB_EHCI)`, `ahb_flush_to(RB_EHCI)`: everything needed for DMA cache maintenance. `dma_addr()` handles SRAM aliasing.
- `memalign()` heap, `udelay()` and `LT_TIMER` for timeouts.
- `irq.h`: `IRQ_EHCI`/`IRQ_OHCI0/1` defined (not enabled), plus the new deferred-work mechanism (`irq_defer_*`), which could later deliver hotplug events.

## Recommendation: USB stack
**Port U-Boot's legacy (non-DM) USB core: `common/usb.c`, `usb_hub.c`, `usb_storage.c`, `drivers/usb/host/ehci-hcd.c`.**
- GPLv2+, so it's compatible with minute's GPLv2.
- Fully synchronous and polling-based, with no threads, no IRQs and no scheduler. It fits minute's single-threaded model as-is.
- Supports big-endian MMIO and descriptors out of the box (`CONFIG_EHCI_MMIO_BIG_ENDIAN` / `CONFIG_EHCI_DESC_BIG_ENDIAN`). Hollywood/Latte EHCI is BE (Linux `ehci-hlwd` sets `big_endian_mmio`/`big_endian_desc`), and Starlet runs BE.
- Already handles hubs, BOT, SCSI READ(10)/(16), READ CAPACITY, TEST UNIT READY and spin-up retries.
- Glue needed: `flush_dcache_range`/`invalidate_dcache_range` → `dc_*` + `ahb_flush_*`, `get_timer`/`mdelay` → `LT_TIMER`, `malloc_cache_aligned` → `memalign(32, …)`, and stub out `blk`/`part`/DM bits.

Alternatives I rejected:
- *TinyUSB*: it has a generic EHCI and MSC host, but its EHCI descriptors are C bitfield structs that assume LE layout. They break on BE GCC, so they would need invasive patching.
- *Kwiirk's ehcmodule (Wii cIOS)*: proven on Starlet, but it's tied to IOS syscalls and threads, and the code is crufty. Still useful as a **reference for Hollywood/Latte EHCI quirks**.

## Do we need proper threads?
**No.** A polling stack with timeouts covers boot-time "SD missing → use USB" and menu use. Threads (or IRQ-driven completion) only pay off for async I/O or background hotplug. If hotplug is wanted later, enable `IRQ_EHCI` with only the Port Change interrupt and use `irq_defer()` to flag "rescan on next disk_status()".

## Implementation steps
1. **Controller bring-up** (`usb.c` `usb_init_2`): pick the EHCI that the external ports are on (verify on wiiubrew Hardware/USB_Host_Controller and IOSU `/dev/usb/ehc*`. Front/rear ports may sit on different EHCIs, so possibly scan all 3). Then: HC reset, set CONFIGFLAG, port power, and the Hollywood-style `EHCI_CTL` (+0xCC) bits if needed. Check whether VBUS is gated by a GPIO/SMC line.
2. **Import the stack** under `source/usb/` (ehci-hcd, usb core, hub, storage) with a small `usb_compat.h` glue header. Add it to the Makefile for the main build only, and keep it out of the boot1/SRAM builds (size).
3. **Block API** (`source/usbstorage.h`): `usbstor_init()`, `usbstor_present()`, `usbstor_read/write(lba, count, buf)`, `usbstor_num_sectors()`, `usbstor_sector_size()`, `usbstor_exit()`.
4. **diskio backend switch** (`fatfs/diskio.c`): a static `enum {DISK_SD, DISK_USB}` chosen in `disk_initialize()`: SD if `sdcard_check_card() != SDMMC_NO_CARD`, else USB. Keep the single volume `"SDMC"` so all `sdmc:` paths work unchanged. Use 32-byte-aligned DMA bounce buffers, like the existing `buffer`.
5. **Boot flow** (`main.c`): in `load_fw_from_sd*` and around `main.c:984` / `ancast.c:948`, treat "SD missing but USB present" as "SD present". Skip the raw-sector fallback (`ancast_iop_load_from_raw_sector`) for USB initially.
6. **Clean handoff**: call `usbstor_exit()` and do an EHCI HC reset (run/stop clear, port release) before booting IOSU/PPC, mirroring `sdcard_exit()`, so IOSU's USB driver starts from a clean state.

## Other gaps / risks
- **FatFs limits**: R0.11a supports FAT12/16/32 with MBR only. It has no exFAT and no GPT, and its 32-bit LBA caps it at 2 TB. Most sticks are fine, but big HDDs often aren't. Upgrading to FatFs R0.15 fixes this, but it's a separate change.
- **Sector size**: `_MAX_SS = 512`. 4Kn USB HDDs would need `_MAX_SS 4096` (more RAM per `FIL`/`FATFS`), so reject them initially.
- **Out of scope**: rednand, `dump.c` raw `sdcard_read` calls and SD partition tooling stay SD-only.
- **Boot latency**: enumeration plus HDD spin-up can take 1–5 s. Only probe USB when SD is absent, and bound it with a timeout.
- **Full/low-speed devices** go to the OHCI companion. EHCI-only covers practically all USB 2.0 sticks and HDDs, so OHCI can be added later if needed.
- **DMA address restrictions**: confirm which memory regions the EHCI can DMA to (cf. `can_sdcard_dma_addr`; the Wii's EHCI was MEM2-only). Allocate descriptors and bounce buffers from a safe region.

## Verification
- Serial/console logs: EHCI caps version, port status on device insert, device/config descriptors, READ CAPACITY.
- Raw test from the interactive console: read LBA 0 and check the MBR signature 0x55AA.
- Boot without an SD card and with a FAT32 USB stick containing `fw.img`. Expected result: it mounts as `sdmc:` and boots, menu file picker works, and a write test (e.g. a dump to USB) completes.
- Regression: with an SD card inserted, the behaviour is unchanged. After handoff, IOSU still sees USB devices normally.

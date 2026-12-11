/*
 *  minute - a port of the "mini" IOS replacement for the Wii U.
 *
 *  Latte glue for the U-Boot EHCI driver: controller lookup, DMA cache
 *  maintenance, timers and the shutdown before handing over to IOSU.
 *
 *  This code is licensed to you under the terms of the GNU GPL, version 2;
 *  see file COPYING or http://www.gnu.org/licenses/old-licenses/gpl-2.0.txt
 */

#include "usbh.h"
#include "ehci.h"
#include "latte.h"

#define HCHALT_TIMEOUT_US   8000
#define HCRESET_TIMEOUT_US  250000

struct latte_ehci {
    u32 base;
    enum rb_client rb;
    enum wb_client wb;
    bool initialized;
};

static struct latte_ehci latte_ehci[CONFIG_USB_MAX_CONTROLLER_COUNT] = {
    { EHCI0_REG_BASE, RB_EHCI, WB_EHCI, false },
    { EHCI1_REG_BASE, RB_EHC1, WB_EHC1, false },
    { EHCI2_REG_BASE, RB_EHC2, WB_EHC2, false },
};

/* controller the current transfer goes to, see ehci_get_ctrl() */
static struct latte_ehci *cur_ehci = &latte_ehci[0];

void ehci_latte_select(struct ehci_ctrl *ctrl)
{
    for (int i = 0; i < CONFIG_USB_MAX_CONTROLLER_COUNT; i++) {
        if ((u32)ctrl->hccr == latte_ehci[i].base) {
            cur_ehci = &latte_ehci[i];
            return;
        }
    }
}

void flush_dcache_range(unsigned long start, unsigned long stop)
{
    if (stop <= start)
        return;
    /* write back our dirty lines, then drop what the EHCI may have prefetched */
    dc_flushrange((void *)start, stop - start);
    ahb_flush_to(cur_ehci->rb);
}

void invalidate_dcache_range(unsigned long start, unsigned long stop)
{
    if (stop <= start)
        return;
    /* make sure EHCI writes reached memory, then drop our stale lines */
    ahb_flush_from(cur_ehci->wb);
    dc_invalidaterange((void *)start, stop - start);
}

void mdelay(u32 ms)
{
    while (ms--)
        udelay(1000);
}

/* LT_TIMER runs at 1.9 MHz (see udelay()) and wraps after ~37 minutes */
#define TICKS_PER_MS 1900

ulong get_timer(ulong base)
{
    static bool started = false;
    static u32 last, rem, ms;

    u32 now = read32(LT_TIMER);
    if (!started) {
        started = true;
        last = now;
    }

    rem += now - last;
    last = now;
    ms += rem / TICKS_PER_MS;
    rem %= TICKS_PER_MS;

    return ms - base;
}

static int latte_handshake(u32 reg, u32 mask, u32 done, int usec)
{
    while (usec > 0) {
        u32 val = read32(reg);
        if (val == ~0u)
            return -1;
        if ((val & mask) == done)
            return 0;
        udelay(5);
        usec -= 5;
    }
    return -1;
}

int ehci_hcd_init(int index, enum usb_init_type init,
                  struct ehci_hccr **hccr, struct ehci_hcor **hcor)
{
    (void)init;

    if (index < 0 || index >= CONFIG_USB_MAX_CONTROLLER_COUNT)
        return -ENODEV;

    struct latte_ehci *e = &latte_ehci[index];
    u32 cap = read32(e->base);
    u32 hcs = read32(e->base + 4);
    u32 caplen = HC_LENGTH(cap);
    u32 version = HC_VERSION(cap);

    printf("EHCI%d @ %08lx: caps %08lx hcsparams %08lx\n", index,
           (unsigned long)e->base, (unsigned long)cap, (unsigned long)hcs);

    if (cap == 0 || cap == ~0u || caplen < 0x10 || caplen > 0x40 ||
        version < 0x0095) {
        printf("EHCI%d: controller does not respond\n", index);
        return -ENODEV;
    }

    *hccr = (struct ehci_hccr *)e->base;
    *hcor = (struct ehci_hcor *)(e->base + caplen);
    e->initialized = true;
    /* ehci_reset()/ehci_common_init() flush caches before any transfer */
    cur_ehci = e;

    return 0;
}

int ehci_hcd_stop(int index)
{
    (void)index;
    return 0;
}

/*
 * Leave the controllers the way IOSU expects them after a cold boot:
 * stopped, reset (CONFIGFLAG cleared, ports routed back to the companions).
 */
void usbh_latte_shutdown(void)
{
    for (int i = 0; i < CONFIG_USB_MAX_CONTROLLER_COUNT; i++) {
        struct latte_ehci *e = &latte_ehci[i];
        if (!e->initialized)
            continue;

        u32 hcor = e->base + HC_LENGTH(read32(e->base));
        u32 usbcmd = hcor + 0x00;
        u32 usbsts = hcor + 0x04;
        u32 usbintr = hcor + 0x08;

        write32(usbintr, 0);
        write32(usbcmd, read32(usbcmd) & ~(CMD_RUN | CMD_ASE | CMD_PSE));
        if (latte_handshake(usbsts, STS_HALT, STS_HALT, HCHALT_TIMEOUT_US))
            printf("EHCI%d: did not halt\n", i);

        write32(usbcmd, CMD_RESET);
        if (latte_handshake(usbcmd, CMD_RESET, 0, HCRESET_TIMEOUT_US))
            printf("EHCI%d: did not reset\n", i);

        write32(usbsts, read32(usbsts));
        e->initialized = false;
    }
}

/*
 *  minute - a port of the "mini" IOS replacement for the Wii U.
 *
 *  Glue that lets the U-Boot USB host stack (common/usb*.c,
 *  drivers/usb/host/ehci-hcd.c) build in minute.
 *
 *  This code is licensed to you under the terms of the GNU GPL, version 2;
 *  see file COPYING or http://www.gnu.org/licenses/old-licenses/gpl-2.0.txt
 */

#ifndef __USB_COMPAT_H__
#define __USB_COMPAT_H__

#include "types.h"
#include "utils.h"
#include "memory.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <malloc.h>
#include <ctype.h>
#include <errno.h>

/* ---- configuration (what U-Boot would get from Kconfig) ---- */

#define CONFIG_USB_MAX_CONTROLLER_COUNT 3
#define CONFIG_USB_HUB_DEBOUNCE_TIMEOUT 1000
#define CONFIG_SYS_MALLOC_LEN           (16 * 1024 * 1024)
#define CONFIG_USB_STORAGE              1
#define CONFIG_USB_EHCI_HCD             1
/* Latte EHCI: big endian registers and descriptors, same as the CPU. */
#define CONFIG_EHCI_MMIO_BIG_ENDIAN     1
#define CONFIG_EHCI_DESC_BIG_ENDIAN     1

/* everything DM/BLK/ENV related is disabled */
#define CONFIG_IS_ENABLED(x)            0

/* ARM926EJ-S data cache line */
#define ARCH_DMA_MINALIGN               32

/* #define USB_DEBUG */
#ifdef USB_DEBUG
#define debug(...)      printf(__VA_ARGS__)
#else
#define debug(...)      do { if (0) printf(__VA_ARGS__); } while (0)
#endif

/* ---- compiler bits ---- */

#ifndef __weak
#define __weak          __attribute__((weak))
#endif
#ifndef __aligned
#define __aligned(x)    __attribute__((aligned(x)))
#endif
#define __maybe_unused  __attribute__((unused))
#define noinline        __attribute__((noinline))

#ifndef BIT
#define BIT(n)          (1UL << (n))
#endif

/* ---- types ---- */

typedef u8  __u8;
typedef u16 __u16;
typedef u32 __u32;
typedef u16 __le16;
typedef u32 __le32;
typedef u16 __be16;
typedef u32 __be32;
typedef unsigned char uchar;
typedef unsigned long ulong;
typedef unsigned int uint;
typedef u32 lbaint_t;
#define LBAF "%lx"

#ifndef U16_MAX
#define U16_MAX 0xFFFF
#endif

/* ---- byte order (the CPU is big endian) ---- */

#define cpu_to_le16(x)  ((u16)__builtin_bswap16((u16)(x)))
#define le16_to_cpu(x)  ((u16)__builtin_bswap16((u16)(x)))
#define cpu_to_le32(x)  ((u32)__builtin_bswap32((u32)(x)))
#define le32_to_cpu(x)  ((u32)__builtin_bswap32((u32)(x)))
#define cpu_to_be16(x)  ((u16)(x))
#define be16_to_cpu(x)  ((u16)(x))
#define cpu_to_be32(x)  ((u32)(x))
#define be32_to_cpu(x)  ((u32)(x))
#define le16_to_cpus(p) do { *(p) = le16_to_cpu(*(p)); } while (0)

#define get_unaligned(p) \
    ({ __typeof__(*(p)) __v; memcpy(&__v, (p), sizeof(__v)); __v; })
#define put_unaligned(v, p) \
    do { __typeof__(*(p)) __v = (v); memcpy((p), &__v, sizeof(__v)); } while (0)

/* ---- MMIO ---- */

#define __raw_readl(a)      read32((u32)(a))
#define __raw_writel(v, a)  write32((u32)(a), (v))

/* ---- arithmetic helpers ---- */

#ifndef ALIGN
#define ALIGN(x, a)         (((x) + ((a) - 1)) & ~((__typeof__(x))(a) - 1))
#endif
#define roundup(x, y)       ((((x) + ((y) - 1)) / (y)) * (y))

#undef min
#undef max
#define min(a, b)           ({ __typeof__(a) _a = (a); __typeof__(b) _b = (b); _a < _b ? _a : _b; })
#define max(a, b)           ({ __typeof__(a) _a = (a); __typeof__(b) _b = (b); _a > _b ? _a : _b; })
#define min3(a, b, c)       min(min(a, b), c)
#define min_t(t, a, b)      min((t)(a), (t)(b))

static inline int usb_log2(u32 v) { return 31 - __builtin_clz(v); }
#define LOG2(x)             usb_log2(x)

/* ---- time ---- */

void mdelay(u32 ms);
ulong get_timer(ulong base);
#define schedule()          do { } while (0)

/* ---- memory / DMA ---- */

#define virt_to_phys(p)     ((u32)(p))

/*
 * Cache maintenance for the EHCI controller that is currently in use.
 * flush: write back CPU cache and invalidate the controller's read buffer.
 * invalidate: drain the controller's write buffer, then drop CPU cache lines.
 */
void flush_dcache_range(unsigned long start, unsigned long stop);
void invalidate_dcache_range(unsigned long start, unsigned long stop);

static inline void *malloc_cache_aligned(size_t size)
{
    return memalign(ARCH_DMA_MINALIGN, ALIGN(size, ARCH_DMA_MINALIGN));
}

/*
 * Stack buffers that are safe to use for DMA: aligned to and padded up to a
 * whole number of cache lines, so invalidating them never hits neighbours.
 */
#define ALLOC_ALIGN_BUFFER(type, name, size, align) \
    u8 __##name[ALIGN((size) * sizeof(type), (align))] __aligned(align); \
    type *name = (type *)__##name

#define ALLOC_CACHE_ALIGN_BUFFER(type, name, size) \
    ALLOC_ALIGN_BUFFER(type, name, size, ARCH_DMA_MINALIGN)

/* ---- minimal linux/list.h ---- */

struct list_head {
    struct list_head *next, *prev;
};

#define LIST_HEAD_INIT(name) { &(name), &(name) }
#define LIST_HEAD(name) struct list_head name = LIST_HEAD_INIT(name)

static inline void list_add_tail(struct list_head *n, struct list_head *head)
{
    struct list_head *prev = head->prev;
    n->next = head;
    n->prev = prev;
    prev->next = n;
    head->prev = n;
}

static inline void list_del(struct list_head *entry)
{
    entry->next->prev = entry->prev;
    entry->prev->next = entry->next;
    entry->next = entry->prev = NULL;
}

static inline int list_empty(const struct list_head *head)
{
    return head->next == head;
}

#define container_of(ptr, type, member) \
    ((type *)((char *)(ptr) - offsetof(type, member)))
#define list_entry(ptr, type, member) container_of(ptr, type, member)
#define list_for_each_entry_safe(pos, n, head, member)                    \
    for (pos = list_entry((head)->next, __typeof__(*pos), member),        \
         n = list_entry(pos->member.next, __typeof__(*pos), member);      \
         &pos->member != (head);                                          \
         pos = n, n = list_entry(n->member.next, __typeof__(*n), member))

#endif /* __USB_COMPAT_H__ */

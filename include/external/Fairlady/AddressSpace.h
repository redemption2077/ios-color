/* SPDX-License-Identifier: MIT */
#ifndef PLZ_ADDRESS_SPACE_H
#define PLZ_ADDRESS_SPACE_H

/* The 24A437 arm64e Objective-C ABI reserves bits [42:3] for the class
 * address in isa. Keep the existing VM allocation limits and TTBR1 layout.
 * TTBR0 uses 16 L0 entries at a 4 KiB translation granule. Only entry zero
 * leads to the existing L1. All other entries MUST be invalid. */
#if CONFIG_FAIRLADY_PHONE && defined(__arm64e__)
#if ARM_PGSHIFT != 12 || T0SZ_BOOT != 26 || T1SZ_BOOT != 26 || \
    __ARM_MIXED_PAGE_SIZE__ || __ARM_KERNEL_PROTECT__ || XNU_MONITOR
#error Review PLZ110 user translation tables for this kernel configuration
#endif
#define PLZ_USER_T0SZ 21ULL
#define PLZ_USER_L0 1
#else
#define PLZ_USER_L0 0
#endif

#endif

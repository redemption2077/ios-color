// SPDX-License-Identifier: BSD-2-Clause-Patent
#ifndef PLZ110_HANDOFF_H
#define PLZ110_HANDOFF_H
#define PLZ_MAGIC 0x5944414c52494146ULL
#define PLZ_KERNEL_LO 0xc7800000ULL
#define PLZ_KERNEL_HI 0xd7800000ULL
#define PLZ_FD 0xc6900000ULL
#define PLZ_FD_BYTES 0x300000ULL
#define PLZ_MAILBOX (PLZ_FD + PLZ_FD_BYTES - 0x1000)
/* Part of XBL's Kernel reservation. The original XNUP is below this,
 * initrd and the Android FDT are checked for overlap on every boot. */
#define PLZ_PHONE_PAYLOAD 0xc8000000ULL
#define PLZ_PHONE_INFO (PLZ_PHONE_PAYLOAD - 0x1000)
#define PLZ_PHONE_LIMIT (PLZ_PHONE_PAYLOAD + 0x04000000ULL)
#define PLZ_GIB 0x40000000ULL
#define PLZ_BANKS 8
#define PLZ_VERSION 6U
#define PLZ_WIRED 1U
#define PLZ_AA616 2U
#define PLZ_AC285 3U
#define PLZ_XNU_LIMIT (1ULL << 38)
#define PLZ_EFI_SPARE 0x08000000ULL

// Shared by PEI and the loader. Preserve natural AArch64 alignment.
struct plz_report {
    unsigned long long magic, fdt, source_fd, bank_start, bank_bytes;
    unsigned long long efi_status, fdt_size;
    unsigned version, wanted, memory_count, reserved_count, dynamic_count;
    unsigned decision, stage, crc;
    unsigned kgsl_chip, kgsl_profile;
    unsigned inputs, io_valid;
    unsigned long long ram[PLZ_BANKS][2]; /* first sorted physical ranges, half open */
    /* Keep the PEI-to-loader v6 offsets, including the unused tail. */
    unsigned reserved0[4];
    unsigned long long initrd_start, initrd_end;
    unsigned long long reserved1[11];
};
_Static_assert(sizeof(struct plz_report) == 352, "PLZ110 report ABI");
enum {
    PLZ_OK,
    PLZ_BAD_SLOT,
    PLZ_FDT_ADDRESS,
    PLZ_FDT_HEADER,
    PLZ_FDT_BOARD,
    PLZ_FDT_LAYOUT,
    PLZ_FDT_MEMORY,
    PLZ_NO_WINDOW,
    PLZ_IMAGE_RANGE
};
unsigned PlzInputTree(const void *);
int PlzIoTree(const void *, unsigned);
unsigned PlzPlan(const void *, unsigned, unsigned, struct plz_report *);
#endif

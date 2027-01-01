// SPDX-License-Identifier: BSD-2-Clause-Patent
// PLZ110, 25821. Both installed XBLs preserve the same 1 MiB UEFI prefix.
// See luuuzzzz/UniXNU-fairlady, v8 SecFdtInit and the C.25 measurements
// in Documentation/fairlady.md. Leave the original scheduler and DT methods intact.
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/FdtLib.h>
#include <Library/MemoryMapHelperLib.h>
#include "PlatformPei.h"
#include "Handoff.h"

extern int PlzContactTree (CONST VOID *Tree, unsigned Size);

STATIC_ASSERT (PLZ_PHONE_PAYLOAD == XNU_PAYLOAD_BASE, "XNUP and BDS must agree");
STATIC_ASSERT (PLZ_PHONE_LIMIT <= PLZ_KERNEL_HI, "XNUP outside Kernel");

// BootShim v10 copies only the FD. Read the Android FDT while the original
// image is still intact and MMU mappings for XBL's Kernel region are live.
STATIC
BOOLEAN
PreparePhonePayload (VOID)
{
  CONST volatile UINT64 *Slot = (CONST volatile UINT64 *)(UINTN)PLZ_MAILBOX;
  struct plz_report Report = {0};
  if (Slot[0] != PLZ_MAGIC || Slot[3] != PLZ_FD || Slot[4] != PLZ_FD_BYTES || Slot[5] != 1)
    return FALSE;
  Report.fdt = Slot[1];
  Report.source_fd = Slot[2];
  if (Report.fdt < PLZ_KERNEL_LO || Report.fdt > PLZ_KERNEL_HI - 40 || (Report.fdt & 7) ||
      Report.source_fd < PLZ_KERNEL_LO || (Report.source_fd & 15) ||
      Report.source_fd > PLZ_PHONE_INFO - PLZ_FD_BYTES - 8)
    return FALSE;
  CONST VOID *Tree = (CONST VOID *)(UINTN)Report.fdt;
  UINT32 Size = FdtTotalSize (Tree);
  if (Size > PLZ_KERNEL_HI - Report.fdt ||
      (Report.fdt < PLZ_PHONE_LIMIT && Report.fdt + Size > PLZ_PHONE_INFO))
    return FALSE;
  Report.fdt_size = Size;
  Report.decision = PlzPlan (Tree, Size, 4, &Report);
  if (Report.decision != PLZ_OK) {
    DEBUG ((DEBUG_ERROR, "PLZ110: ABL FDT check %u\n", Report.decision));
    return FALSE;
  }
  if (Report.inputs == PLZ_AA616 && !PlzContactTree (Tree, Size))
    Report.inputs = PLZ_WIRED;
  UINT64 Source = Report.source_fd + PLZ_FD_BYTES;
  CONST UINT32 *Header = (CONST UINT32 *)(UINTN)Source;
  if (Source + 8 > Report.fdt || Header[0] != SIGNATURE_32 ('X','N','U','P') ||
      Header[1] < 24 || Header[1] > PLZ_PHONE_INFO - Source - 8 ||
      Header[1] > Report.fdt - Source - 8)
    return FALSE;
  Report.magic = PLZ_MAGIC;
  Report.version = PLZ_VERSION;
  CopyMem ((VOID *)(UINTN)PLZ_PHONE_INFO, &Report, sizeof (Report));
  CopyMem ((VOID *)(UINTN)PLZ_PHONE_PAYLOAD, Header, 8 + Header[1]);
  DEBUG ((DEBUG_INFO, "PLZ110: XNUP ready at 0x%lx, GPU %x, input %u\n",
          (UINT64)PLZ_PHONE_PAYLOAD, Report.kgsl_chip, Report.inputs));
  return TRUE;
}

#define PREFIX_BASE  0xC6800000ULL
#define PREFIX_END   0xC6900000ULL
#define XBL_DT_BASE  0x81A00000ULL
#define XBL_DT_END   0x81A60000ULL
#define SHARED_IMEM  0x14680000ULL
#define SCHEDULER    0xC683FE98ULL
#define DTB_EXT      0xC683F118ULL
#define DTB_GLOBAL   0xC684D100ULL

STATIC
BOOLEAN
FairladyProtocolsValid (IN CONST UINT8 *Prefix)
{
  CONST UINT64 *Sched = (CONST UINT64 *)(Prefix + (SCHEDULER - PREFIX_BASE));
  CONST UINT64 *Dtb = (CONST UINT64 *)(Prefix + (DTB_EXT - PREFIX_BASE));
  if (Sched[0] != 0x1000B || Dtb[0] != 0x10003 ||
      Sched[11] != 0xC683FE70 || Dtb[1] != 0xC6815A60 || Dtb[6] != 0xC6815AD0) {
    return FALSE;
  }
  // The firmware's FV list creation immediately calls Lock->InitLock.
  for (UINTN I = 1; I <= 11; ++I) {
    if (Sched[I] < PREFIX_BASE || Sched[I] > PREFIX_END - sizeof (UINT64)) {
      return FALSE;
    }
  }
  // The two read-only DT accessors must load this exact DTB global.
  return ReadUnaligned64 ((CONST UINT64 *)(Prefix + 0x3FE70)) == 0xC682BEDC &&
         ReadUnaligned64 ((CONST UINT64 *)(Prefix + 0x15A70)) == 0xF9408108900001C8ULL &&
         ReadUnaligned64 ((CONST UINT64 *)(Prefix + 0x15AE4)) == 0xF9408108900001C8ULL;
}

VOID
GetXblHobAddresses (
  OUT EFI_PHYSICAL_ADDRESS *SchedulerInterfaceAddr,
  OUT EFI_PHYSICAL_ADDRESS *DtbExtensionAddr)
{
  EFI_MEMORY_REGION_DESCRIPTOR Fd = {0};
  EFI_MEMORY_REGION_DESCRIPTOR Dt = {0};
  EFI_MEMORY_REGION_DESCRIPTOR Cookie = {0};
  *SchedulerInterfaceAddr = *DtbExtensionAddr = 0;
  if (!PreparePhonePayload ()) {
    DEBUG ((DEBUG_ERROR, "PLZ110: unsafe ABL memory layout or invalid XNUP\n"));
    return;
  }
  LocateMemoryRegionByName ("FD_Reserved", &Fd);
  LocateMemoryRegionByName ("XBL_DT", &Dt);
  LocateMemoryRegionByName ("IMEM_Cookie_Base", &Cookie);
  if (Fd.Address != PREFIX_BASE || Fd.Length != PREFIX_END - PREFIX_BASE ||
      Dt.Address != XBL_DT_BASE || Dt.Length != XBL_DT_END - XBL_DT_BASE ||
      Cookie.Address != SHARED_IMEM || Cookie.Length < 0x64 ||
      !FairladyProtocolsValid ((CONST UINT8 *)(UINTN)Fd.Address)) {
    DEBUG ((DEBUG_ERROR, "PLZ110: incompatible XBL firmware handoff\n"));
    return;
  }

  // This is the firmware configuration FDT. The Android FDT in the
  // boot image has a different device hierarchy and is not a substitute.
  UINT64 Address = *(volatile CONST UINT64 *)(UINTN)(Cookie.Address + 0x58);
  UINT32 Size = *(volatile CONST UINT32 *)(UINTN)(Cookie.Address + 0x60);
  VOID *Fdt = (VOID *)(UINTN)Address;
  if (Address < XBL_DT_BASE || Address >= XBL_DT_END || (Address & 7) ||
      Size < 40 || Size > XBL_DT_END - Address || FdtCheckHeader (Fdt) != 0 ||
      FdtTotalSize (Fdt) > Size ||
      FdtPathOffset (Fdt, "/soc/clock-controllers/clock-controller@100000") < 0) {
    DEBUG ((DEBUG_ERROR, "PLZ110: XBL configuration FDT unavailable\n"));
    return;
  }

  *(volatile UINT64 *)(UINTN)DTB_GLOBAL = Address;
  MemoryFence ();
  *DtbExtensionAddr = DTB_EXT;
  *SchedulerInterfaceAddr = SCHEDULER;
  DEBUG ((DEBUG_INFO, "PLZ110: firmware FDT and scheduler ready\n"));
}

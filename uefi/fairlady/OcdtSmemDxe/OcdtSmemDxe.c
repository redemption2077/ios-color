// SPDX-License-Identifier: BSD-2-Clause-Patent
// The original ABL has already published project data when Mu starts.
// PLZ110 OplusProject obtains storage, fills it from OCDT, then looks
// it up again. SmemDxe can report success with no allocation on re-entry.
// Keep that one boot-services copy local if the second allocation fails.
// See luuuzzzz/UniXNU-fairlady v7b. PLZ110 uses 0x98, not 0x88 bytes.
#include <Uefi.h>
#include <Protocol/EFISmem.h>
#include <Library/DebugLib.h>
#include <Library/UefiBootServicesTableLib.h>

#define OCDT_ITEM 135
STATIC UINT64 mOcdt[0x98 / sizeof (UINT64)];
STATIC BOOLEAN mLocal;
STATIC EFI_SMEM_PROTOCOL *mOriginal;
STATIC EFI_SMEM_PROTOCOL mInterface;

STATIC EFI_STATUS EFIAPI
Allocate (int Item, unsigned Size, VOID **Address)
{
  if (Item != OCDT_ITEM || Size != sizeof (mOcdt))
    return mOriginal->AllocFunc (Item, Size, Address);
  if (Address == NULL)
    return EFI_INVALID_PARAMETER;
  if (!mLocal) {
    *Address = NULL;
    EFI_STATUS Status = mOriginal->AllocFunc (Item, Size, Address);
    if (EFI_ERROR (Status) || *Address != NULL)
      return Status;
    DEBUG ((DEBUG_WARN, "PLZ110: using boot-local storage for OCDT\n"));
    mLocal = TRUE;
  }
  *Address = mOcdt;
  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI
Lookup (int Item, unsigned *Size, VOID **Address)
{
  if (Item != OCDT_ITEM || !mLocal)
    return mOriginal->GetFunc (Item, Size, Address);
  if (!Size || !Address)
    return EFI_INVALID_PARAMETER;
  *Size = sizeof (mOcdt);
  *Address = mOcdt;
  return EFI_SUCCESS;
}

EFI_STATUS EFIAPI
OcdtSmemEntry (EFI_HANDLE Image, EFI_SYSTEM_TABLE *SystemTable)
{
  // APRIORI dispatches us immediately after SmemDxe, before its clients.
  // The original provider and its table stay resident and unmodified.
  EFI_HANDLE Provider = NULL;
  UINTN Bytes = sizeof (Provider);
  EFI_STATUS Status = gBS->LocateHandle (ByProtocol, &gEfiSMEMProtocolGuid, NULL, &Bytes, &Provider);
  if (EFI_ERROR (Status))
    return Status;
  Status = gBS->HandleProtocol (Provider, &gEfiSMEMProtocolGuid, (VOID **)&mOriginal);
  if (EFI_ERROR (Status) || !mOriginal || mOriginal->Revision != EFI_SMEM_PROTOCOL_REVISION ||
      !mOriginal->AllocFunc || !mOriginal->GetFunc)
    return EFI_UNSUPPORTED;
  mInterface = *mOriginal;
  mInterface.AllocFunc = Allocate;
  mInterface.GetFunc = Lookup;
  return gBS->ReinstallProtocolInterface (Provider, &gEfiSMEMProtocolGuid, mOriginal, &mInterface);
}

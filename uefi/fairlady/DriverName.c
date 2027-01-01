// SPDX-License-Identifier: BSD-2-Clause-Patent
// UEFI_DIAG=log only. Keep the last loaded module readable on a recording.
#define SerialPortWrite MuSerialPortWrite
#include "MuFrameBuffer.c"
#undef SerialPortWrite

UINTN EFIAPI
SerialPortWrite (UINT8 *Buffer, UINTN Length)
{
  STATIC CONST UINT64 Glyphs[] = GLYPH_FONT;
  EFI_PHYSICAL_ADDRESS Base;
  UINT64 Bytes;
  UINTN Written = MuSerialPortWrite (Buffer, Length);
  if (Length <= 4 || Length > 48 || CompareMem (Buffer + Length - 4, ".efi", 4) != 0 ||
      EFI_ERROR (GetFrameBufferMemory (&Base, &Bytes)) || FB_BPP != 4 ||
      FB_WIDTH != 1216 || FB_HEIGHT != 2640 || Bytes < FB_WIDTH * FB_HEIGHT * FB_BPP)
    return Written;
  // Leave the last log line and the framebuffer cursor untouched.
  UINT8 *Row = (UINT8 *)(UINTN)Base + 96 * FB_WIDTH * FB_BPP;
  UINT32 Scale = Length > 32 ? 4 : 6;
  ZeroMem (Row, 80 * FB_WIDTH * FB_BPP);
  for (UINTN I = 0; I < Length; I++) {
    if (Buffer[I] >= 32 && Buffer[I] <= 126)
      DrawGlyph (Row + (24 + I * 6 * Scale) * FB_BPP, Glyphs[Buffer[I] - 32], Scale);
  }
  WriteBackInvalidateDataCacheRange (Row, 80 * FB_WIDTH * FB_BPP);
  MicroSecondDelay (90000);
  return Written;
}

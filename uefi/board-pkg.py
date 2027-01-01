#!/usr/bin/env python3
"""uefi/board-pkg.py BOARD OUT: the Mu-Silicium device package for BOARD, written to OUT (OUT/BOARD.dsc, ...).

popsicle (Xiaomi 17 Pro Max) is uefi/popsiclePkg as it is. pandora (Xiaomi 17 Pro) is the same package under its own
name: the same SM8850, the same memory map, the same FD place and the same XNU payload region (the mofasama branch's
pandoraPkg, booted on a 17 Pro 2026-12-16, was exactly this). Only these differ:

  the panel (Simple Frame Buffer)   1220 x 2656 (popsicle's 1200 x 2608): the loader tells the phones apart by it
                                    (arch/arm64/boot/dts/pandora/board.dts loader { fb-width })
  SMBIOS model, retail SKU          "17 Pro", 25098PN5AC

Made from popsiclePkg at every build, so that whatever upstream changes in it reaches pandora too.
"""
import os
import shutil
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
SRC = HERE / 'popsiclePkg'
TEXT = {'.fdf', '.dsc', '.dec', '.inc', '.inf', '.txt', '.py', '.c', '.h', '.toml'}

BOARDS = {
    'fairlady': [
        ('PcdFrameBufferWidth|1200', 'PcdFrameBufferWidth|1216'),
        ('PcdFrameBufferHeight|2608', 'PcdFrameBufferHeight|2640'),
        ('PcdSmbiosSystemManufacturer|"Xiaomi"', 'PcdSmbiosSystemManufacturer|"OnePlus"'),
        ('PcdSmbiosSystemModel|"17 Pro Max"', 'PcdSmbiosSystemModel|"15T"'),
        ('PcdSmbiosSystemRetailSku|"2509FPN0BC"', 'PcdSmbiosSystemRetailSku|"PLZ110"'),
        ('Platforms/Xiaomi', 'Platforms/OnePlus'),
        ('0x81200000, 0x00200000', '0x81300000, 0x00100000'),
        ('0x15000000, 0x00200000', '0x15000000, 0x00100000'),
        ('  INF Binaries/popsicle/MiPkg/Protocol/MiToken/MiTokenDxe.inf', ''),
    ],
    'pandora': [
        ('PcdFrameBufferWidth|1200', 'PcdFrameBufferWidth|1220'),
        ('PcdFrameBufferHeight|2608', 'PcdFrameBufferHeight|2656'),
        ('PcdSmbiosSystemModel|"17 Pro Max"', 'PcdSmbiosSystemModel|"17 Pro"'),
        ('PcdSmbiosSystemRetailSku|"2509FPN0BC"', 'PcdSmbiosSystemRetailSku|"25098PN5AC"'),
    ],
}


def main():
    if len(sys.argv) != 3:
        sys.exit('usage: board-pkg.py BOARD OUT')
    board, out = sys.argv[1], Path(sys.argv[2])
    if out.exists():
        shutil.rmtree(out)
    shutil.copytree(SRC, out)
    if board == 'popsicle':
        return
    if board not in BOARDS:
        sys.exit(f'board-pkg.py: no package for {board} (popsicle, {", ".join(BOARDS)})')
    for old in ('popsicle.dsc', 'popsicle.fdf', 'popsicle.dec'):
        if (out / old).exists():
            (out / old).rename(out / old.replace('popsicle', board))
    must = dict.fromkeys(a for a, _ in BOARDS[board])
    for p in sorted(out.rglob('*')):
        if not p.is_file() or p.suffix.lower() not in TEXT:
            continue
        try:
            s = p.read_text(encoding='utf-8')
        except UnicodeDecodeError:
            continue
        t = s
        for a, b in BOARDS[board]:
            if a in t:
                t = t.replace(a, b)
                must.pop(a, None)
        t = t.replace('popsicle', board).replace('Popsicle', board.capitalize())
        if board == 'fairlady' and p.name in ('APRIORI.inc', 'DXE.inc'):
            smem = '  INF Binaries/fairlady/QcomPkg/Drivers/SmemDxe/SmemDxe.inf'
            if t.count(smem) != 1:
                sys.exit('PLZ110: check SmemDxe dispatch order')
            t = t.replace(smem, smem + '\n  INF fairladyPkg/OcdtSmemDxe/OcdtSmemDxe.inf')
            # Mu's SM8850 drivers for running after ABL, as used by the
            # OnePlus 15T UEFI port. Keep the PLZ110 FDT and SecParti.cfg.
            # Stock XBL-only PMIC code tries to touch locked channels here.
            for inf in ('ButtonsDxe/ButtonsDxe', 'SPMIDxe/SPMIDxe', 'PmicDxe/PmicDxeLa',
                        'QcomChargerDxe/QcomChargerDxeLAGio', 'TzDxe/TzDxeLA',
                        'UsbConfigDxe/UsbConfigDxe', 'UsbMsdDxe/UsbMsdDxe'):
                path = '/QcomPkg/Drivers/' + inf + '.inf'
                t = t.replace('Binaries/fairlady' + path, 'Binaries/infiniti' + path)
        if board == 'fairlady' and p.name == 'MemoryMapLib.c':
            # The whole 64 MiB buffer now lives inside the existing
            # reserved Kernel region. Never map Xiaomi's payload or
            # add a second, overlapping descriptor for the new one.
            start = t.index('  // HakiOS: where the boot shim')
            t = t[:start] + t[t.index('  {"Display_Reserved"', start):]
        if board == 'fairlady' and p.name == 'RAW.inc':
            # SimpleFb uses the existing AA616 scanout. No Xiaomi panel XML.
            t = t.split('!if $(USE_CUSTOM_DISPLAY_DRIVER)')[0]
        if t != s:
            p.write_text(t, encoding='utf-8', newline='')
    if must:
        sys.exit(f'board-pkg.py: popsiclePkg no longer has {", ".join(must)}: see what upstream changed')
    if board == 'fairlady':
        # Keep the board-specific PEI changes in the generated package.
        # Other Mu platforms still get QcomPkg's own HOB discovery.
        source = out.parents[2] / 'Silicon/Qualcomm/QcomPkg/Library/PlatformPeiLib'
        shutil.copytree(HERE / 'fairlady/OcdtSmemDxe', out / 'OcdtSmemDxe')
        dst = out / 'Library/PlatformPeiLib'
        shutil.copytree(source, dst)
        for src in ('XblProtocols.c', 'Handoff.h', 'MemoryPlan.c', 'TouchTree.c'):
            shutil.copyfile(HERE / 'fairlady' / src, dst / Path(src).name)
        shutil.copyfile(HERE.parent / 'drivers/board/fairlady/Gen8Profile.h', dst / 'Gen8Profile.h')
        inf = dst / 'PlatformPeiLib.inf'
        inf.write_text(inf.read_text()
                       .replace('  XblProtocols.c', '  XblProtocols.c\n  MemoryPlan.c\n  TouchTree.c')
                       .replace('[LibraryClasses]', '[LibraryClasses]\n  FdtLib\n  BaseMemoryLib'))
        peim = dst / 'PlatformPei.c'
        start = '  BuildXblHobs (SchedulerInterfaceAddr, DtbExtensionAddr);'
        body = peim.read_text()
        if body.count(start) != 1:
            sys.exit('PLZ110: check the updated PlatformPeiLib handoff')
        peim.write_text(body.replace(start,
            '  if (!SchedulerInterfaceAddr || !DtbExtensionAddr) return EFI_UNSUPPORTED;\n' + start))
        dsc = out / 'fairlady.dsc'
        flags = '  *_*_AARCH64_CC_FLAGS = -DFAIRLADY_C25=1 -DXNU_PAYLOAD_BASE=0xC8000000ULL'
        config = dsc.read_text().replace('[BuildOptions]', '[BuildOptions]\n' + flags)
        config = config.replace('[Components]', '[Components]\n  fairladyPkg/OcdtSmemDxe/OcdtSmemDxe.inf')
        if os.environ.get('UEFI_DIAG') == 'log':
            # Retain Mu's normal log. Its address and PDB name are separate writes.
            # Display the name in large type before the driver takes control.
            fb = out / 'Library/FrameBufferSerialPortLib'
            shutil.copytree(out.parents[2] / 'Silicon/Silicium/SiliciumPkg/Library/FrameBufferSerialPortLib', fb)
            c = fb / 'FrameBufferSerialPortLib.c'
            c.rename(fb / 'MuFrameBuffer.c')
            shutil.copyfile(HERE / 'fairlady/DriverName.c', c)
            config = config.replace('SilentFrameBufferSerialPortLib', 'FrameBufferSerialPortLib')
        # Keep KaanapaliPkg's PlatformSecLib. Its MDP stream list is a
        # preserve list. UFSDxe needs the old UFS domain (SID 0x60) released.
        dsc.write_text(config.replace('[LibraryClasses]', '''[LibraryClasses]
  PlatformPeiLib|fairladyPkg/Library/PlatformPeiLib/PlatformPeiLib.inf'''))
    (out / 'FdtBlob' / 'Source.txt').write_text(
        f'SOURCE: the live device tree of YOUR phone ({board}), /sys/firmware/fdt under HyperOS, as\n'
        'tools/ios-hyper/phone/pull-phone.sh copies it (arrange-phone-files.py: PHONE/uefi/BOARD.dtb). Never published.\n',
        encoding='utf-8')


if __name__ == '__main__':
    main()

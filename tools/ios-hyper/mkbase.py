#!/usr/bin/env python3
"""mkbase.py --mu MU --fd UEFI.fd --dtb DTB --payload PAYLOAD.bin -o BASE.img: the phone's base boot image, an Android boot
image (header v4, Mu-Silicium's mkbootimg.py and ramdisk) whose kernel is

    gzip(BootShim + UEFI.fd + "XNUP" payload) + DTB

-- what `fastboot boot` starts and what mkrecovery.py takes as --base (it keeps the header, the BootShim, the device tree
and the ramdisk, and puts its own UEFI image and loader payload in). The BootShim (Mu-Silicium's, with uefi/patches'
payload copy) copies the UEFI image to FD_BASE and the payload to PAYLOAD_BASE (popsiclePkg's MemoryMapLib "XNU
Payload" region). Made from uefi/build.sh's Mu-Silicium tree: its BootShim is built here.
"""
import argparse
import gzip
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys

FD_BASE, FD_SIZE = 0xC6900000, 0x300000
PAYLOAD_BASE, PAYLOAD_MAX = 0xE0600000, 0x04000000

ap = argparse.ArgumentParser()
ap.add_argument('--board', choices=('popsicle', 'pandora', 'fairlady'), default='popsicle')
ap.add_argument('--mu', required=True, help="uefi/build.sh's Mu-Silicium tree")
ap.add_argument('--fd', required=True)
ap.add_argument('--dtb', required=True)
ap.add_argument('--payload', required=True, help='an "XNUP" container (arch/arm64/boot/mkpayload.py)')
ap.add_argument('--cc', help='C compiler for the fairlady BootShim (the build passes host.sh\'s choice)')
ap.add_argument('-o', '--output', required=True)
args = ap.parse_args()

shim_dir = os.path.join(args.mu, 'BootShim')
for f in ('BootShim.elf', 'BootShim.bin'):
    try:
        os.unlink(os.path.join(shim_dir, f))
    except FileNotFoundError:
        pass
cmd = ['make', 'REQUIRES_KERNEL_HEADER=1', f'FD_BASE={FD_BASE:#x}', f'FD_SIZE={FD_SIZE:#x}',
       f'CFLAGS=--target=aarch64-linux-gnu -DPAYLOAD_BASE={PAYLOAD_BASE:#x}']
if args.board == 'fairlady':
    # Keep x0 across the FD relocation. PEI validates the real ABL FDT
    # before copying XNUP in the Kernel reservation. No early DDR writes
    # at the Xiaomi address, no dummy ramdisk on the Android v4 boot image.
    # Compile with the compiler host.sh resolved (Xcode on macOS, LLVM on
    # Linux/WSL), and link with zig's lld on both so the raw shim is the same.
    # This step must not call xcrun: the final packaging runs outside the
    # kernel's xcrun wrapper.
    src = Path(shim_dir).resolve() / 'BootShim.S'
    cc = args.cc or os.environ.get('FL_DARWIN_CC') or shutil.which('clang')
    if not cc or not os.path.isfile(cc):
        sys.exit('mkbase.py: no C compiler for the PLZ110 BootShim (pass --cc or set FL_DARWIN_CC)')
    subprocess.check_call([cc, '-target', 'aarch64-none-elf', '-ffreestanding',
                           '-fno-builtin', '-fno-stack-protector', '-fshort-wchar', '-mgeneral-regs-only',
                           '-DFAIRLADY_C25=1', '-DREQUIRES_KERNEL_HEADER=1', f'-DFD_BASE={FD_BASE:#x}', f'-DFD_SIZE={FD_SIZE:#x}',
                           '-c', src, '-o', 'BootShim.elf'], cwd=shim_dir)
    subprocess.check_call([sys.executable, '-m', 'ziglang', 'ld.lld', '--oformat=binary', '-Ttext=0',
                           '-e', '0', '-o', 'BootShim.bin', 'BootShim.elf'], cwd=shim_dir)
if sys.platform == 'darwin':
    if args.board != 'fairlady':
        subprocess.check_call(cmd + ['BootShim.elf'], cwd=shim_dir)
        subprocess.check_call([sys.executable, '-m', 'ziglang', 'ld.lld', '--oformat=binary', '-Ttext=0',
                               '-e', '0', '-o', 'BootShim.bin', 'BootShim.elf'], cwd=shim_dir)
elif args.board != 'fairlady':
    subprocess.check_call(cmd, cwd=shim_dir, stdout=subprocess.DEVNULL)
shim = open(os.path.join(shim_dir, 'BootShim.bin'), 'rb').read()
fd = open(args.fd, 'rb').read()
if len(fd) != FD_SIZE:
    sys.exit(f'mkbase.py: {args.fd} is {len(fd)} bytes, not {FD_SIZE}')
if args.board == 'fairlady':
    if hashlib.sha256(shim).hexdigest() != '051c77be6c83471a37989712b1dfa8bc162b11a968b21054765fc8caf731cb55':
        sys.exit('mkbase.py: expected the 176-byte PLZ110 v10 entry')
    if fd[-4096:] != b'\xff' * 4096:
        sys.exit('mkbase.py: last FD page needed for the v10 mailbox')
payload = open(args.payload, 'rb').read()
if payload[:4] != b'XNUP' or len(payload) > PAYLOAD_MAX - 0x1000:
    sys.exit(f'mkbase.py: {args.payload} is not an XNUP payload (or too big)')
blob = shim + fd + payload
blob += b'\0' * (-len(blob) % 16)
kernel = args.output + '.kernel~'
open(kernel, 'wb').write(gzip.compress(blob, 6, mtime=0) + open(args.dtb, 'rb').read())
try:
    ramdisk = [] if args.board == 'fairlady' else ['--ramdisk', os.path.join(args.mu, 'Resources/ramdisk')]
    subprocess.check_call([sys.executable, os.path.join(args.mu, 'Resources/Scripts/mkbootimg.py'), '--kernel', kernel,
                           *ramdisk, '--header_version', '4', '-o', args.output])
finally:
    os.unlink(kernel)
print(f'mkbase.py: {args.output}: {os.path.getsize(args.output)} bytes (shim {len(shim)}, payload {len(payload)})')

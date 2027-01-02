#!/usr/bin/env python3
"""PLZ110 host build steps for ios-hyper."""
import argparse
import os
from pathlib import Path
import plistlib
import shutil
import subprocess
import sys

import ios27
from ios27 import digest, require

HW = Path(__file__).resolve().parent
REPO = HW.parents[2]
HOST = os.environ.get("FL_HOST_OS", os.uname().sysname)


def call(*args):
    subprocess.run(args, cwd=REPO, check=True)


def check_root(work):
    """Reject a cached image that mobile cannot traverse, even on a boot-only rebuild."""
    sys.path.insert(0, str(REPO / 'tools/apfs'))
    import apfs
    for image, name, paths in (
        ('flashboot.apfs', 'Boot', ('/sbin/launchd',)),
        ('root.apfs', 'hakios', ('/etc/inject.conf', '/lib/libhakios.dylib', '/lib/libhakios-sb.dylib',
                                 '/lib/libhakios-brightness.dylib', '/lib/HakiosMetal.bundle/HakiosMetal')),
    ):
        container = apfs.Container(str(work / 'boot' / image))
        try:
            volume, = container.volumes()
            require(volume.volname == name, f'unexpected volume in {image}')
            for path in paths:
                for entry in (*reversed(Path(path).parents), Path(path)):
                    hit = volume.lookup(str(entry))
                    inode = volume.inode(hit[0]) if hit else None
                    directory = str(entry) != path
                    allowed = 0o5 if directory or path == '/sbin/launchd' else 0o4
                    require(inode and hit[1] == (4 if directory else 8) and inode.mode & allowed == allowed,
                            f'{image}: {entry} unavailable to mobile. Rebuild from STEP=small.')
        finally:
            container.close()


def unpack(work, ipsw):
    """Mount Apple's volumes on macOS; use the shared 7-Zip unpacker elsewhere."""
    ios = Path(os.environ.get('IOS', work / 'ios27'))
    ios.mkdir(parents=True, exist_ok=True)
    ios27.VOL.mkdir(parents=True, exist_ok=True)
    require(digest(ipsw) == ios27.SHA, 'expected iPhone12,1 iOS 27.0 24A437 IPSW')
    if HOST != 'Darwin':
        # The Linux/WSL path is the one the upstream project uses for the
        # Xiaomi boards. It extracts the bitcode-compressed files and links
        # that 7-Zip cannot materialize; selected APFS volumes need hdiutil
        # and therefore stay macOS-only.
        ios27.manifest(ipsw)
        call('bash', REPO / 'darwin/tools/unpack.sh', ipsw, ios)
        require((ios / 'BuildManifest.plist').is_file(), 'shared unpacker left no BuildManifest.plist')
        manifest = plistlib.loads((ios / 'BuildManifest.plist').read_bytes())
        require(manifest.get('ProductBuildVersion') == '24A437' and
                'iPhone12,1' in manifest.get('SupportedProductTypes', []),
                'shared unpacker produced another IPSW')
        print(f'unpacked iOS 27.0 (24A437) in {ios}')
        return
    parts = {'OS': 'rootfs', ios27.SYSTEM: 'cryptex/os', ios27.APP: 'cryptex/app'}
    for name, image, _ in ios27.volumes(ipsw):
        target = ios / parts[name]
        target.mkdir(parents=True, exist_ok=True)
        if not target.is_mount():
            require(not any(target.iterdir()), f'refusing to cover {target}')
            call('hdiutil', 'attach', '-readonly', '-nobrowse', '-noautoopen', '-mountpoint', target, image)
        mounted = plistlib.loads(subprocess.check_output(['hdiutil', 'info', '-plist']))['images']
        require(any(Path(m['image-path']).resolve() == image.resolve() and
                    any(e.get('mount-point') == str(target) for e in m.get('system-entities', []))
                    for m in mounted if 'image-path' in m), f'unexpected mount at {target}')
        if name == 'OS' and not (ios / 'var.skel').is_file():
            (ios / 'var.skel').write_bytes(ios27.skeleton(image))
    shutil.copyfile(ios27.DEST / 'BuildManifest.plist', ios / 'BuildManifest.plist')
    dyld = ios / 'dyld'
    if not dyld.is_symlink():
        dyld.symlink_to('cryptex/os/System/Library/Caches/com.apple.dyld')
    require(dyld.resolve() == (ios / 'cryptex/os/System/Library/Caches/com.apple.dyld').resolve(), 'wrong cache')


def graphics(work):
    """Share the native Turnip and metal2vulkan builds with the PLZ110 port."""
    obj = Path(os.environ.get('OBJ', work / 'ios27/obj'))
    obj.mkdir(parents=True, exist_ok=True)
    external = Path(os.environ['EXT'])
    gpu, vk = [], []
    for mode, flags in [('hyper', []), ('arm64e', ['--arm64e'])]:
        src = external / ('gpu-' + mode)
        tu = external / ('turnip-arm64e' if flags else 'turnip')
        if not (tu / 'libvulkan_freedreno.dylib').is_file() or \
                (REPO / 'external/turnip/mesa-85fda3b-popsicle.patch').stat().st_mtime > (tu / 'libvulkan_freedreno.dylib').stat().st_mtime:
            call('bash', HW / 'turnip.sh', *flags)
        call(sys.executable, HW / 'gpu.py', mode)
        call('bash', HW / 'metal.sh', *flags)
        gpu.append(src / 'HakiosMetal')
        vk.append(tu / 'libvulkan_freedreno.dylib')
    for pair in (gpu, vk):
        path = obj / pair[0].name
        call(os.environ['FL_DARWIN_LIPO'], '-create', *pair, '-output', path)
        call(os.environ['LDID'], '-Cadhoc', '-S', path)
        path.chmod(0o755)
        if os.environ.get('FL_DARWIN_CODESIGN_KIND') == 'rcodesign':
            # rcodesign 0.29's verify rejects valid ad hoc signatures (the
            # bundles it signs pass Apple's codesign on macOS). Its sign call
            # already succeeded; here check the two required slices survived.
            archs = subprocess.check_output(
                [os.environ['FL_DARWIN_LIPO'], '-archs', str(path)], text=True).split()
            require(set(archs) == {'arm64', 'arm64e'} and len(archs) == 2, f'{path}: wrong slices {archs}')
        else:
            call(os.environ['FL_DARWIN_CODESIGN'], '--verify', '--all-architectures', path)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=('unpack', 'graphics', 'check-root'))
    parser.add_argument('work', type=Path)
    parser.add_argument('ipsw', type=Path, nargs='?')
    a = parser.parse_args()
    if a.action == 'unpack':
        unpack(a.work.resolve(), a.ipsw)
    elif a.action == 'check-root':
        check_root(a.work.resolve())
    else:
        graphics(a.work.resolve())

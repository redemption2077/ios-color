#!/usr/bin/env python3
"""Build the ios-hyper Mu board package with Xcode, Mu BaseTools and Zig's COFF linker."""
from pathlib import Path
import os
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
sys.path.insert(0, str(ROOT / 'tools/ios-hyper/fairlady'))
from sources import REPOS, git

mu = Path(os.environ['MU']).resolve()
board = os.environ['BOARD']
base = mu / 'Mu_Basecore'
tools = base / 'BaseTools'
host = mu / 'host-bin'
conf = mu / 'Conf'
jobs = os.environ.get('BUILD_JOBS', '5')


def run(*args, **kw):
    subprocess.run(args, check=True, **kw)


sources = {
    "Mu-Silicium": mu,
    "mu_basecore": base,
    "mu_plus": mu / "Common/Mu",
    "mu_oem_sample": mu / "Common/Mu_OEM_Sample",
    "mu-libfdt": base / "MdePkg/Library/BaseFdtLib/libfdt",
    "mu-brotli": base / "BaseTools/Source/C/BrotliCompress/brotli",
    "mu-syst": base / "MdePkg/Library/MipiSysTLib/mipisyst",
    "mu-oniguruma": base / "MdeModulePkg/Universal/RegularExpressionDxe/oniguruma",
}


def export(name, where):
    source = git(name)
    stamp = where / ".fairlady-source"
    if stamp.exists():
        if stamp.read_text().strip() != REPOS[name][1]:
            raise ValueError(f"new sources need a fresh workspace: {where}")
        return
    where.mkdir(parents=True, exist_ok=True)
    if any(where.iterdir()):
        raise ValueError(f"not replacing {where}")
    with subprocess.Popen(["git", "-C", source, "archive", "HEAD"], stdout=subprocess.PIPE) as archive:
        subprocess.run(["tar", "xf", "-", "-C", where], stdin=archive.stdout, check=True)
        if archive.wait():
            raise RuntimeError(f"git archive failed: {name}")
    stamp.write_text(REPOS[name][1] + "\n")


def prepare():
    REPOS['mu-spdm'] = ('DMTF/libspdm', 'f55cf6d48ec69b4ac60a63903e9c6a2cb0fd155d')
    REPOS['mu-ssl'] = ('openssl/openssl', '67b5686b4419b4cb8caa502711c41815f5279751')
    for name, dst in sources.items():
        export(name, dst)
    export('mu-brotli', base / 'MdeModulePkg/Library/BrotliCustomDecompressLib/brotli')
    export('mu-spdm', base / 'SecurityPkg/DeviceSecurity/SpdmLib/libspdm')
    export('mu-ssl', mu / 'Silicon/Silicium/OpensslPkg/Library/OpensslLib/openssl')
    for name, dst in [('mu-silicium', mu), ('mu-basecore', base)]:
        patch = HERE / 'patches' / (name + '.patch')
        stamp = dst / '.ios-hyper-patch'
        if not stamp.is_file():
            run('git', 'init', '-q', dst)
            run('git', 'apply', '--whitespace=nowarn', patch, cwd=dst)
            shutil.copyfile(patch, stamp)
        elif stamp.read_bytes() != patch.read_bytes():
            run('git', 'apply', '-R', stamp, cwd=dst)
            run('git', 'apply', '--whitespace=nowarn', patch, cwd=dst)
            shutil.copyfile(patch, stamp)
    # Use the exact infiniti UFS driver pinned by uefi/build.sh.
    vendor = ROOT / 'upstream/mu-binaries'
    rev = next(l.split()[-1] for l in (HERE / 'BASE.txt').read_text().splitlines() if l.split()[:2] == ['submodule', 'Binaries'])
    if not (vendor / '.git').exists():
        run('git', 'init', '-q', vendor)
        run('git', 'remote', 'add', 'origin', 'https://github.com/Project-Silicium/Device-Binaries.git', cwd=vendor)
        run('git', 'sparse-checkout', 'set', 'infiniti', cwd=vendor)
        run('git', 'fetch', '--filter=blob:none', '--depth=1', 'origin', rev, cwd=vendor)
        run('git', 'checkout', '-q', '--detach', rev, cwd=vendor)
    if subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=vendor, text=True).strip() != rev:
        raise SystemExit('wrong Device-Binaries revision')
    link = mu / 'Binaries/infiniti'
    link.parent.mkdir(exist_ok=True)
    if not link.exists():
        link.symlink_to(vendor / 'infiniti')
    host.mkdir(exist_ok=True)
    conf.mkdir(exist_ok=True)
    clang = subprocess.check_output(['/usr/bin/xcrun', '--find', 'clang'], text=True).strip()
    zig = subprocess.check_output([ROOT / '.venv/bin/python3', '-c', 'import ziglang;print(ziglang.__path__[0])'], text=True).strip() + '/zig'
    for name, cmd in [('llvm-lib', f'"{zig}" lib'), ('lld-link', f'"{zig}" lld-link'), ('clang', f'"{clang}"')]:
        f = host / name
        f.write_text(f'#!/bin/sh\nexec {cmd} "$@"\n')
        f.chmod(0o755)
    for name in ('target', 'tools_def', 'build_rule'):
        data = (tools / 'Conf' / (name + '.template')).read_text().replace(' -flto ', ' -fno-lto ')
        (conf / (name + '.txt')).write_text(data)
    run('make', '-C', tools / 'Source/C', '-j' + jobs, 'HOST_ARCH=AARCH64',
        env=dict(os.environ, EDK2_PATH=str(base), PYTHON_COMMAND=sys.executable), stdout=subprocess.DEVNULL)


def build(output):
    pkg = f'{board}Pkg'
    packages = [mu / 'Platforms/OnePlus', mu / 'Common/Mu', mu / 'Common/Mu_OEM_Sample', base,
                mu / 'Silicon/Qualcomm', mu / 'Silicon/Silicium']
    env = dict(os.environ, WORKSPACE=str(mu), EDK_TOOLS_PATH=str(tools), CONF_PATH=str(conf),
               PACKAGES_PATH=os.pathsep.join(map(str, packages)), PYTHON_COMMAND=sys.executable,
               PYTHONPATH=str(tools / 'Source/Python'), CLANG_BIN=str(host) + '/',
               PATH=os.pathsep.join([str(Path(sys.executable).parent), str(host), str(tools / 'Source/C/bin'),
                                     str(tools / 'BinWrappers/PosixLike'), os.environ['PATH']]))
    opts = ['FD_BASE=0xC6900000', 'FD_SIZE=0x300000', 'FD_BLOCKS=0x300', 'ENABLE_SECUREBOOT=0',
            'DEVICE_MODEL=' + board, 'MEMORY_PROTECTION=TRUE', 'SHIP_MODE=FALSE', 'BUILDID_STRING=ios-hyper']
    run(sys.executable, tools / 'Source/Python/build/build.py', '-a', 'AARCH64', '-b', 'DEBUG', '-t', 'CLANGPDB',
        '-p', f'{pkg}/{board}.dsc', '-n', jobs, *[x for opt in opts for x in ('-D', opt)], env=env, cwd=mu)
    fd = mu / 'Build' / pkg / 'DEBUG_CLANGPDB/FV/SILICIUM_UEFI.fd'
    if fd.stat().st_size != 0x300000:
        raise SystemExit(f'{fd}: unexpected size')
    shutil.copyfile(fd, output)


if __name__ == '__main__':
    if sys.argv[1] == '--fetch':
        prepare()
    else:
        build(sys.argv[1])

"""The fairlady host-tool resolver: Linux/WSL uses LLVM + theos' cctools.

    python3 workbench/fairlady_host_test.py

No real cross toolchain is needed: the test lays out executable stand-ins and
asks host.sh which paths it would use. The checked-in ColorOS menu art is also
checked so a Linux build cannot silently depend on generating it with Swift.
"""
import hashlib
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HOST = ROOT / 'tools/ios-hyper/fairlady/host.sh'
BASH = shutil.which('bash') or 'bash'


class LinuxResolution(unittest.TestCase):
    def setUp(self):
        self.dir = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.dir)
        self.theos = self.dir / 'theos'
        self.llvm = self.dir / 'llvm/bin'
        self.bin = self.dir / 'bin'
        self.sdk = self.theos / 'sdks/iPhoneOS16.5.sdk'
        self.rcodesign = self.dir / 'rcodesign'
        self.sdk.mkdir(parents=True)
        self.bin.mkdir(parents=True)
        for name in ('clang', 'clang++', 'llvm-ar', 'llvm-ranlib', 'llvm-nm', 'llvm-strip',
                     'llvm-lipo', 'llvm-otool', 'llvm-install-name-tool'):
            self.tool(self.llvm / name)
        self.tool(self.theos / 'toolchain/linux/iphone/bin/ld')
        self.tool(self.theos / 'toolchain/linux/iphone/bin/ldid')
        self.tool(self.rcodesign)
        self.tool(self.bin / '7z')
        # host.sh calls dirname; keep the stand-ins away from any ldid or
        # rcodesign that happens to be installed on the machine running tests.
        (self.bin / 'dirname').symlink_to(shutil.which('dirname'))
        self.env = {
            'HOME': str(self.dir),
            'PATH': str(self.bin),
            'FL_HOST_OS': 'Linux',
            'THEOS': str(self.theos),
            'LLVM': str(self.llvm),
            'RCODESIGN': str(self.rcodesign),
        }

    @staticmethod
    def tool(path):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text('#!/bin/sh\nexit 0\n')
        path.chmod(0o755)

    def resolve(self, *names):
        script = 'source "$1"; shift; for n in "$@"; do printf "%s=%s\\n" "$n" "${!n}"; done'
        result = subprocess.run(
            [BASH, '-c', script, 'bash', str(HOST), *names],
            env=self.env, text=True, capture_output=True, check=True)
        return dict(line.split('=', 1) for line in result.stdout.splitlines())

    def test_linux_selects_llvm_and_theos(self):
        values = self.resolve(
            'FL_HOST_OS', 'FL_DARWIN_SDK', 'FL_DARWIN_CC', 'FL_DARWIN_CXX',
            'FL_DARWIN_AR', 'FL_DARWIN_NM', 'FL_DARWIN_LIPO', 'DARWIN_LD',
            'LDID', 'FL_DARWIN_CODESIGN', 'FL_DARWIN_CODESIGN_KIND', 'FL_7Z',
        )
        self.assertEqual(values['FL_HOST_OS'], 'Linux')
        self.assertEqual(values['FL_DARWIN_SDK'], str(self.sdk))
        self.assertEqual(values['FL_DARWIN_CC'], str(self.llvm / 'clang'))
        self.assertEqual(values['FL_DARWIN_CXX'], str(self.llvm / 'clang++'))
        self.assertEqual(values['FL_DARWIN_AR'], str(self.llvm / 'llvm-ar'))
        self.assertEqual(values['FL_DARWIN_NM'], str(self.llvm / 'llvm-nm'))
        self.assertEqual(values['FL_DARWIN_LIPO'], str(self.llvm / 'llvm-lipo'))
        self.assertEqual(values['DARWIN_LD'], str(self.theos / 'toolchain/linux/iphone/bin/ld'))
        self.assertEqual(values['LDID'], str(self.theos / 'toolchain/linux/iphone/bin/ldid'))
        self.assertEqual(values['FL_DARWIN_CODESIGN'], str(self.rcodesign))
        self.assertEqual(values['FL_DARWIN_CODESIGN_KIND'], 'rcodesign')
        self.assertEqual(values['FL_7Z'], str(self.bin / '7z'))

    def test_hash_helper_has_one_textual_answer(self):
        sandbox = ':'.join([str(self.bin), '/usr/bin', '/bin'])
        script = 'source "$1"; printf x | fl_sha256'
        result = subprocess.run(
            [BASH, '-c', script, 'bash', str(HOST)],
            env={**self.env, 'PATH': sandbox}, text=True, capture_output=True, check=True)
        self.assertEqual(result.stdout.strip(), hashlib.sha256(b'x').hexdigest())


class MenuArt(unittest.TestCase):
    def test_coloros_is_kept_as_source_for_linux(self):
        header = ROOT / 'tools/ios-hyper/fairlady/coloros.h'
        text = header.read_text()
        self.assertIn('static const uint32_t coloros_pal[]', text)
        self.assertIn('static const struct menu_image img_coloros = {240, 58,', text)
        build = ROOT / 'ios-hyper-build.sh'
        self.assertIn('tools/ios-hyper/fairlady/coloros.h', build.read_text())
        self.assertNotIn('xcrun swift', build.read_text())


class XnuClang(unittest.TestCase):
    """Linux LLVM needs Apple clang's ptrauth-intrinsics feature macro."""

    def test_arm64e_only(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            host_bin = root / 'xnu-deps/host/bin'
            host_bin.mkdir(parents=True)
            (host_bin / 'xnu-clang').symlink_to(ROOT / 'kernel/host/xnu-clang')
            compiler = root / 'llvm/clang'
            compiler.parent.mkdir()
            compiler.write_text('#!/bin/sh\nprintf "%s\\n" "$@"\n')
            compiler.chmod(0o755)
            fake = root / 'bin'
            fake.mkdir()
            uname = fake / 'uname'
            uname.write_text('#!/bin/sh\necho Linux\n')
            uname.chmod(0o755)
            env = {
                'HOME': tmp,
                'PATH': f'{fake}:{compiler.parent}:/usr/bin:/bin',
                'XNU_CLANG_DIR': str(compiler.parent),
                'XNU_SDK_VERSION': '16.5',
            }

            def args(arch):
                result = subprocess.run(
                    [str(host_bin / 'xnu-clang'), '-arch', arch, '-c', 'x.c'],
                    env=env, text=True, capture_output=True, check=True)
                return result.stdout.splitlines()

            arm64e = args('arm64e')
            self.assertIn('-D__PTRAUTH_INTRINSICS__=1', arm64e)
            self.assertTrue(any(a.endswith('ptrauth_compat.h') for a in arm64e))
            arm64 = args('arm64')
            self.assertNotIn('-D__PTRAUTH_INTRINSICS__=1', arm64)
            self.assertFalse(any(a.endswith('ptrauth_compat.h') for a in arm64))


if __name__ == '__main__':
    unittest.main()

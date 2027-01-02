"""The fairlady host-tool resolver: Linux/WSL uses LLVM + theos' cctools.

    python3 workbench/fairlady_host_test.py

No real cross toolchain is needed: the test lays out executable stand-ins and
asks host.sh which paths it would use. The checked-in ColorOS menu art is also
checked so a Linux build cannot silently depend on generating it with Swift.
"""
import hashlib
import os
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


class Packaging(unittest.TestCase):
    def test_bootshim_uses_the_host_compiler_on_both_hosts(self):
        mkbase = (ROOT / 'tools/ios-hyper/mkbase.py').read_text()
        build = (ROOT / 'ios-hyper-build.sh').read_text()
        self.assertNotIn("'xcrun'", mkbase)
        self.assertIn("args.cc or os.environ.get('FL_DARWIN_CC')", mkbase)
        self.assertIn("'-m', 'ziglang'", mkbase)
        self.assertIn('--cc "$FL_DARWIN_CC"', build)
        self.assertIn('migrated the older cache', build)
        setup = (ROOT / 'tools/ios-hyper/phone/ios-hyper-setup.sh').read_text()
        self.assertNotIn('[ -s "$1" ]', setup)
        self.assertIn('[ "$(blockdev --getsize64 "$1")" -gt 0 ]', setup)
        self.assertIn('segment_used()', setup)
        self.assertNotIn('bs=1 skip="$_off_lo"', setup)
        self.assertIn('bs=4096 skip="$_seg_block" count="$_seg_blocks"', setup)


class IdentityIsolation(unittest.TestCase):
    def setUp(self):
        self.dir = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.dir)
        self.repo = self.dir / 'repo'
        tools = self.repo / 'tools/ios-hyper/fairlady'
        tools.mkdir(parents=True)
        for name in ('build.sh', 'host.sh'):
            shutil.copy(ROOT / 'tools/ios-hyper/fairlady' / name, tools / name)
        self.legacy = self.repo / 'private/PLZ110/config/hakios/identity/fairlady'
        self.legacy.parent.mkdir(parents=True)
        self.seed = '0123456789abcdef'
        self.legacy.write_text(self.seed + '\n')
        self.work = self.dir / 'work'
        (self.work / 'out').mkdir(parents=True)
        (self.work / 'boot').mkdir()
        self.env = {
            'HOME': str(self.dir), 'PATH': os.environ['PATH'], 'FL_HOST_OS': 'Linux',
            'THEOS': str(self.dir / 'theos'), 'LLVM': str(self.dir / 'llvm'),
            'REPO': str(self.repo), 'WORK': str(self.work), 'PHONE': str(self.dir / 'phone'),
            'IPSW': str(self.dir / 'ipsw'), 'PHONE_PULL': str(self.dir / 'pull'), 'BOARD': 'fairlady',
        }

    def resolve(self, extra=None):
        env = dict(self.env)
        env.pop('XDG_CONFIG_HOME', None)
        env.update(extra or {})
        script = 'source "$REPO/tools/ios-hyper/fairlady/build.sh"; printf "%s" "${XDG_CONFIG_HOME:-}"'
        result = subprocess.run([BASH, '-c', script], env=env, text=True, capture_output=True, check=True)
        return result.stdout

    def test_a_new_work_never_inherits_the_legacy_seed(self):
        self.assertEqual(self.resolve(), str(self.work))
        self.assertFalse((self.work / 'hakios/identity/fairlady').exists())

    def test_an_old_build_keeps_the_seed_its_image_used(self):
        (self.work / 'out/boot-avb.img').write_bytes(b'payload identity=' + self.seed.encode() + b'\0')
        self.assertEqual(self.resolve(), str(self.work))
        self.assertEqual((self.work / 'hakios/identity/fairlady').read_text(), self.seed + '\n')
        self.assertEqual((self.work / 'hakios/identity/fairlady').stat().st_mode & 0o777, 0o600)

    def test_explicit_config_wins_without_migration(self):
        explicit = self.dir / 'explicit'
        self.assertEqual(self.resolve({'XDG_CONFIG_HOME': str(explicit)}), str(explicit))
        self.assertFalse((self.work / 'hakios/identity/fairlady').exists())

    def test_an_existing_per_work_seed_is_not_replaced(self):
        seed = self.work / 'hakios/identity/fairlady'
        seed.parent.mkdir(parents=True)
        seed.write_text('fedcba9876543210\n')
        (self.work / 'out/boot-avb.img').write_bytes(b'payload identity=' + self.seed.encode() + b'\0')
        self.assertEqual(self.resolve(), str(self.work))
        self.assertEqual(seed.read_text(), 'fedcba9876543210\n')

    def test_an_image_with_another_seed_does_not_import_the_legacy_one(self):
        (self.work / 'out/boot-avb.img').write_bytes(b'payload identity=fedcba9876543210\0')
        self.assertEqual(self.resolve(), str(self.work))
        self.assertFalse((self.work / 'hakios/identity/fairlady').exists())


class PhoneCache(unittest.TestCase):
    def run_phone(self, work, board='popsicle'):
        env = {**os.environ, 'ONLY': 'phone', 'BOARD': board, 'WORK': str(work), 'PHONE_PULL': ''}
        return subprocess.run([BASH, str(ROOT / 'ios-hyper-build.sh')], env=env, cwd=ROOT,
                              text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=300)

    def test_old_xiaomi_cache_gets_the_slot_neutral_vbmeta_name(self):
        work = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, work)
        (work / 'phone').mkdir()
        (work / '.board').write_text('popsicle\n')
        (work / 'phone/.done').touch()
        (work / 'phone/boot_a-vbmeta.bin').write_bytes(b'footer')
        result = self.run_phone(work)
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertEqual((work / 'phone/boot-vbmeta.bin').read_bytes(), b'footer')
        self.assertEqual((work / 'phone/boot_a-vbmeta.bin').read_bytes(), b'footer')

    def test_a_broken_cache_without_a_pull_is_explained(self):
        work = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, work)
        (work / 'phone').mkdir()
        (work / '.board').write_text('popsicle\n')
        (work / 'phone/.done').touch()
        result = self.run_phone(work)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('no boot-vbmeta.bin', result.stdout)


class UsbSequence(unittest.TestCase):
    def test_first_v2_frame_and_reconnect_start_at_zero(self):
        compiler = shutil.which(os.environ.get('CC', 'cc'))
        if compiler is None:
            self.skipTest('no host C compiler')
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / 'usbmux_seq_test'
            build = subprocess.run(
                [compiler, '-std=gnu11', '-pthread', str(ROOT / 'workbench/usbmux_seq_test.c'), '-o', str(binary)],
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            self.assertEqual(build.returncode, 0, build.stdout)
            run = subprocess.run([str(binary)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                 text=True, timeout=20)
            self.assertEqual(run.returncode, 0, run.stdout)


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

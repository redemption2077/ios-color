#!/usr/bin/env python3
"""Apply ios-hyper's second link and verify that only weak imports were redirected."""
import argparse
import re
import shlex
import subprocess
import os
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--arm64e", action="store_true")
options = parser.parse_args()
arch = "arm64e" if options.arm64e else "arm64"
work = Path(os.environ["EXT"]) / ("turnip-arm64e" if options.arm64e else "turnip")
prefix = "/hakios/lib"
build = work / "obj"
target = "src/freedreno/vulkan/libvulkan_freedreno.dylib"
out = work / "libvulkan_freedreno.dylib"
stub_dylib = None


def imports(file):
    return subprocess.check_output([os.environ["FL_DARWIN_NM"], "-m", "-u", file], text=True).splitlines()


# A text-based linker export list, as external/turnip/build.sh:78-93.
# No substitute code or companion library goes on the device. Absent entries
# must remain weak (NULL). Never mask a strong unresolved symbol.
missing = set()
for line in imports(build / target):
    if "(dynamically looked up)" not in line:
        continue
    m = re.fullmatch(r"\s*\(undefined\) weak external (_[A-Za-z0-9_.$]+) \(dynamically looked up\)", line)
    if not m:
        raise ValueError(f"nonweak or unrecognized lookup: {line}")
    missing.add(m[1])
if not missing:
    raise ValueError("unexpected initial link, review upstream recipe")
tbd = work / "absent-weak.tbd"
tbd.write_text(f"--- !tapi-tbd\ntbd-version: 4\ntargets: [ {arch}-ios ]\n"
               f"install-name: '{prefix}/libtu-absent.dylib'\nexports:\n"
               f"  - targets: [ {arch}-ios ]\n    symbols: [\n      " +
               ",\n      ".join(sorted(missing)) + "\n    ]\n...\n")


def make_weak_stub():
    """A real dylib for Theos ld64, which cannot weak-link our text stub.

    The dylib is never installed. It gives the final link names for symbols
    that must remain weak and NULL at run time.
    """
    obj = work / "absent-weak-stub.o"
    dylib = work / "absent-weak-stub.dylib"
    assembly = work / "absent-weak-stub.s"
    name = "arm64e-apple-ios16.0" if options.arm64e else "arm64-apple-ios16.0"
    assembly.write_text(".text\n.p2align 2\n" + "".join(
        f".globl {symbol}\n{symbol}:\n\tret\n" for symbol in sorted(missing)))
    subprocess.run([os.environ["FL_DARWIN_CC"], "-target", name, "-c", str(assembly), "-o", str(obj)],
                   cwd=build, check=True)
    subprocess.run([os.environ["DARWIN_LD"], "-arch", arch, "-dylib", "-platform_version", "ios", "16.0", "16.0",
                    "-install_name", f"{prefix}/libtu-absent.dylib", "-o", str(dylib), str(obj)],
                   cwd=build, check=True)
    return dylib


weak_file = tbd
if os.environ.get("FL_HOST_OS") != "Darwin":
    stub_dylib = make_weak_stub()
    weak_file = stub_dylib
command = subprocess.check_output(["ninja", "-t", "commands", target], text=True, cwd=build).splitlines()[-1]
args = shlex.split(command)
if args[0] != os.environ["FL_DARWIN_CXX"]:
    raise ValueError("unexpected linker driver")
# The build's cross file normally carries this already. Keep the second
# link on the same ld64 (theos' on Linux) when an older cross file did not.
ld_path = f"--ld-path={os.environ['DARWIN_LD']}"
if not any(arg.startswith("--ld-path=") for arg in args):
    args.insert(1, ld_path)
args.remove("-Wl,-undefined,dynamic_lookup")
args[args.index("-o")+1] = str(out)
args[args.index("-Wl,-install_name,@rpath/libvulkan_freedreno.dylib")] = f"-Wl,-install_name,{prefix}/libvulkan_freedreno.dylib"
if options.arm64e:
    args.append("-Wl,-adhoc_codesign")
subprocess.run([*args, f"-Wl,-weak_library,{weak_file.resolve()}"], cwd=build, check=True)
lines = imports(out)
if any("dynamically looked up" in line for line in lines):
    raise ValueError("unresolved flat imports")
weak = {line.split("weak external ")[1].split()[0] for line in lines
        if "weak external " in line and "libtu-absent" in line}
if weak != missing:
    raise ValueError(f"unexpected weak set after relink: {len(weak)} vs {len(missing)}")
print(f"Turnip: {len(weak)} weak entry points, no dynamic_lookup")

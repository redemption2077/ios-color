#!/usr/bin/env python3
"""Build independent iOS arm64 GPU libraries. No emulation, signing or packaging."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
from llvmlite import binding as llvm
from sources import ROOT, REPOS, git

PATCHES = ROOT / "external/metal2vulkan"
BUILD = Path(os.environ["EXT"])


def run(*args, **kw):
    subprocess.run(args, check=True, **kw)


def prepare(name, work, patches):
    src = git(name)
    out = work / name
    if not (out / ".git").is_dir():
        run("git", "clone", "--quiet", "--no-checkout", src, out)
        run("git", "-C", out, "checkout", "-q", "--detach", REPOS[name][1])
    # Keep the last successful patch index. An upstream patch update may
    # advance that exact tree, but never overwrite local edits.
    index = work / (name + ".index")
    def output(*args, **kw):
        return subprocess.check_output(["git", *args], cwd=out, **kw)

    if output("ls-files", "--others", "--exclude-standard"):
        raise ValueError(f"untracked source in {out}")
    if output("rev-parse", "HEAD").strip().decode() != REPOS[name][1] or subprocess.run(
            ["git", "diff", "--quiet"], cwd=out).returncode != 0:
        raise ValueError(f"unexpected local changes in {out}")
    with tempfile.TemporaryDirectory(dir=work) as tmp:
        pending = Path(tmp) / "index"
        env = dict(os.environ, GIT_INDEX_FILE=str(pending))
        run("git", "read-tree", "HEAD", cwd=out, env=env)
        for patch in patches:
            run("git", "apply", "--cached", patch, cwd=out, env=env)
        expected = output("write-tree", env=env).strip()
        current = output("write-tree").strip()
        if current != expected:
            previous = output("write-tree", env=dict(env, GIT_INDEX_FILE=str(index))).strip() if index.exists() else None
            if current not in (previous, output("rev-parse", "HEAD^{tree}").strip()):
                raise ValueError(f"unexpected local changes in {out}")
            delta = output("diff", "--binary", "--no-ext-diff", current, expected)
            run("git", "apply", "--index", "-", input=delta, cwd=out)
            if output("write-tree").strip() != expected:
                raise ValueError(f"patch update failed in {out}")
        pending.replace(index)
    return out


def assemble(source, dest):
    if llvm.llvm_version_info < (21,):
        raise ValueError("LLVM 21+ required")
    module = llvm.parse_assembly(source.read_text())
    module.verify()
    # One upstream function-constant fixture deliberately uses the SPIR-V triple.
    if not module.triple.startswith(("air64", "spirv-unknown-vulkan")):
        raise ValueError(f"not an AIR module: {source}")
    dest.write_bytes(module.as_bitcode())
    return str(dest)


def main(mode):
    native = mode == "arm64e"
    work = BUILD / ("gpu-" + mode)
    work.mkdir(parents=True, exist_ok=True)
    version = "nightly-2026-12-25" if native else "1.99.1"
    env = dict(os.environ,
               CARGO_BUILD_JOBS=os.environ.get("JOBS", "4"), RUSTUP_TOOLCHAIN=version,
               IPHONEOS_DEPLOYMENT_TARGET="16.0")
    env["SDKROOT"] = subprocess.check_output(["xcrun", "--sdk", "iphoneos", "--show-sdk-path"], text=True).strip()
    env["CC_aarch64_apple_ios"] = "/usr/bin/clang"
    env["AR_aarch64_apple_ios"] = "/usr/bin/ar"
    if native:
        env.update(CC_arm64e_apple_ios="/usr/bin/clang",AR_arm64e_apple_ios="/usr/bin/ar",
                   CFLAGS_arm64e_apple_ios="-target arm64e-apple-ios27.0 -isysroot "+env["SDKROOT"],
                   IPHONEOS_DEPLOYMENT_TARGET="27.0")
    patches = [PATCHES / "metal2vulkan-13d88d6e.patch"]
    source = prepare("metal-hyper", work, patches)
    am = prepare("AdrenoMetal", work, [PATCHES / "adrenometal-bfb49d4.patch"])
    bridge = am / "bridge/NativeMetalBridge.rs"
    name = "adreno-metal-bridge"
    rid = hashlib.sha256((REPOS['metal-hyper'][1]+'\n').encode() +
                         b"".join(p.read_bytes() for p in patches)).hexdigest()[:32]
    if native:
        from ffi27 import configure
        source, bridge, calls, abi, target_spec = configure(work, source, bridge, env)
        rid = hashlib.sha256((rid + abi).encode()).hexdigest()[:32]
    env.update(NMB_RUNTIME_ID=rid, NMB_COMPONENT_ID="m2v-"+rid)
    env["NMB_SCANOUT_AIR"] = assemble(am / "shaders/scanout_convert.ll", work / "scanout.air")
    env["NMB_YCBCR_AIR"] = assemble(am / "shaders/ycbcr_convert.ll", work / "ycbcr.air")
    env["NMB_FC_AIR"] = assemble(source / "crates/metal2vulkan-validation/fixtures/public/kernel_function_constant_gate_fold.ll",
                                 work / "fc.air")
    lock = PATCHES / "Cargo.lock"
    env["NMB_FIXTURE_AIR"] = assemble(source / "crates/metal2vulkan-validation/fixtures/public/examples/runtime_examples.ll",
                                      work / "runtime.air")
    crate = work / "bridge"
    crate.mkdir(exist_ok=True)
    env["CARGO_TARGET_DIR"] = str(work / "target")
    (crate / "Cargo.toml").write_text(f"""[package]
name = "{name}"
version = "0.1.0"
edition = "2024"
rust-version = "1.98"
[workspace]
[features]
inline-submit = []
[lib]
crate-type = ["staticlib"]
path = "{bridge}"
[dependencies]
metal2vulkan = {{path = "{source}/crates/metal2vulkan", features = ["ash"]}}
metal2vulkan-runtime = {{path = "{source}/crates/metal2vulkan-runtime"}}
libc = "0.2"
sha2 = {{version = "0.10", features = ["asm"]}}
[profile.release]
panic = "unwind"
opt-level = 2
codegen-units = 8
""")
    shutil.copyfile(lock, crate / "Cargo.lock")
    flags = []
    target = "arm64e-apple-ios" if native else "aarch64-apple-ios"
    if native:
        flags+=["-Zjson-target-spec", "-Zbuild-std=std,panic_unwind"]
    run("cargo", "build", "--release", "--locked", "--target", target_spec if native else target, *flags, env=env, cwd=crate)
    lib = work / "target" / target / "release" / ("lib" + name.replace("-", "_") + ".a")
    output = work / "libhyper.a"
    shutil.copyfile(lib, output)
    if native:
        run("xcrun", "ar", "rcs", output, calls)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("mode", choices=["hyper", "arm64e"])
    main(p.parse_args().mode)

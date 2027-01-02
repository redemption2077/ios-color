"""Build Clang-owned C ABI edges for the two native 24A437 GPU targets."""

import hashlib
import json
import os
import shutil
import subprocess
import tempfile
from pathlib import Path

from ios27 import digest, require
from sources import ROOT

LOCAL = Path(__file__).resolve().parent / "abi"
TOOLCHAIN = "nightly-2026-12-25"
SYS = Path(subprocess.check_output(["rustup", "run", TOOLCHAIN, "rustc", "--print", "sysroot"], text=True).strip())
STD = Path("lib/rustlib/src/rust/library/std/src/sys")
INCLUDE = Path(os.environ["EXT"]) / "turnip-arm64e/mesa/include"
HEADER = INCLUDE / "vulkan/vulkan_core.h"
CC = [
    os.environ["FL_DARWIN_CC"],
    "-isysroot",
    os.environ["FL_DARWIN_SDK"],
    "-target",
    "arm64e-apple-ios27.0",
    "-std=c11",
    "-I",
    INCLUDE,
    "-I",
    ROOT / "include/external",
]


def replace(path, pairs):
    src = path.read_text()
    for before, after, count in pairs:
        require(
            src.count(before) == count,
            "unexpected callback pattern in " + path.name + ": " + before,
        )
        src = src.replace(before, after)
    path.write_text(src)


def std_source(work):
    # The toolchain itself is immutable. cargo -Zbuild-std reads the
    # library below the sysroot reported by this private rustc copy.
    dest = work / "sysroot"
    if not dest.exists():
        with tempfile.TemporaryDirectory(dir=work) as d:
            sysroot = Path(d) / "toolchain"
            shutil.copytree(SYS, sysroot, symlinks=True)
            thread = sysroot / STD / "thread/unix.rs"
            tls = sysroot / STD / "thread_local/key/unix.rs"
            require(
                thread.resolve().is_relative_to(sysroot)
                and tls.resolve().is_relative_to(sysroot),
                "external rust-src",
            )
            require(
                digest(thread)
                == "06fb887a39628dcb67cf8ee466ef0bea6f966657384a081ff74308fff7867402"
                and digest(tls)
                == "73df7d0d62586674efbb6cd7998cc643b139719ea603cad030315ad55a90003c",
                "different pinned rust-src",
            )
            replace(
                thread,
                [
                    (
                        "let ret = libc::pthread_create(&mut native, attr.get(), thread_start, data as *mut _);",
                        """unsafe extern "C" {
            fn plz_pthread_create(native: *mut libc::pthread_t, attr: *const libc::pthread_attr_t,
                                  data: *mut libc::c_void) -> libc::c_int;
        }
        let ret = plz_pthread_create(&mut native, attr.get(), data as *mut _);""",
                        1,
                    ),
                    (
                        '        extern "C" fn thread_start(data:',
                        '        #[unsafe(export_name="plz_std_thread_start")]\n        extern "C" fn thread_start(data:',
                        1,
                    ),
                ],
            )
            shutil.copyfile(LOCAL / "pthread.rs", tls)
            sysroot.rename(dest)
    rustc = dest / "bin/rustc"
    require(
        Path(subprocess.check_output([rustc, "--print", "sysroot"], text=True).strip())
        == dest,
        "unexpected standard library location",
    )
    require(
        digest(dest / STD / "thread_local/key/unix.rs") == digest(LOCAL / "pthread.rs"),
        "local pthread implementation drift",
    )
    return rustc


def target_file(rustc, work):
    # A native TLS descriptor emitted by this rustc is invoked with BLR,
    # but dyld binds its address with arm64e authentication. Use Rust's
    # POSIX TLS implementation, keeping all arm64e features unchanged.
    args = [rustc, "-Zunstable-options", "--print", "target-spec-json", "--target"]
    original = json.loads(subprocess.check_output([*args, "arm64e-apple-ios"]))
    require(
        original["has-thread-local"]
        and original["llvm-target"] == "arm64e-apple-ios"
        and {"+paca", "+pacg"} <= set(original["features"].split(",")),
        "unexpected Rust target",
    )
    spec = {**original, "has-thread-local": False}
    target = work / "arm64e-apple-ios.json"
    target.write_text(json.dumps(spec, indent=2) + "\n")
    effective = json.loads(subprocess.check_output([*args, target]))
    require(
        not effective.get("has-thread-local", False)
        and all(
            effective.get(k) == original[k]
            for k in ("features", "llvm-target", "arch", "data-layout", "vendor", "os")
        ),
        "unexpected Darwin target change",
    )
    return target


def commands():
    ast = json.loads(
        subprocess.check_output(
            [*CC, "-x", "c", "-Xclang", "-ast-dump=json", "-fsyntax-only", HEADER]
        )
    )
    rows = {}
    for row in ast["inner"]:
        name = row.get("name", "")
        if row.get("kind") != "FunctionDecl" or not name.startswith("vk"):
            continue
        if name in ("vkGetInstanceProcAddr", "vkGetDeviceProcAddr"):
            continue
        result = row["type"]["qualType"].split(" (", 1)[0]
        args = [
            a["type"]["qualType"]
            for a in row.get("inner", [])
            if a["kind"] == "ParmVarDecl"
        ]
        require(
            not row.get("variadic")
            and args
            and not any("(" in x for x in args)
            and result
            in (
                "void",
                "VkResult",
                "VkDeviceAddress",
                "VkDeviceSize",
                "uint32_t",
                "uint64_t",
            ),
            "review Vulkan prototype: " + name,
        )
        require(name not in rows, "duplicate Vulkan prototype")
        rows[name] = (result, args)
    require(
        len(rows) == 765 and "vkQueueSubmit" in rows and "vkCreateInstance" in rows,
        "Vulkan command inventory",
    )
    return rows


def dispatch(work):
    rows = commands()
    # Vulkan's loader API returns PFN_vkVoidFunction. ash converts this
    # opaque symbol to its precise type before use. Only the bodies in
    # dispatch.inc call actual ICD addresses, with the header's own PFN type.
    c = [
        "static const char *const commands[] = {",
        *[f'"{n}",' for n in sorted(rows)],
        "};",
        f"static _Atomic(PFN_vkVoidFunction) targets[{len(rows) * 2}];",
    ]
    declarations = ['unsafe extern "system" {']
    addresses = [
        "fn address(code:u32) -> vk::PFN_vkVoidFunction {",
        "    match code {",
        "        1 => unsafe { core::mem::transmute::<vk::PFN_vkGetInstanceProcAddr, vk::PFN_vkVoidFunction>(instance_proc) },",
        "        2 => unsafe { core::mem::transmute::<vk::PFN_vkGetDeviceProcAddr, vk::PFN_vkVoidFunction>(device_proc) },",
    ]
    for ix, name in enumerate(sorted(rows)):
        result, args = rows[name]
        params = ", ".join(f"{t} a{i}" for i, t in enumerate(args))
        forwarding = ", ".join(f"a{i}" for i in range(len(args)))
        for side in range(2):
            slot = 2 * ix + side
            sym = f"plz_{name}_{side}"
            code = ["    " + ("" if result == "void" else "return ") + f"f({forwarding});"]
            c.extend(
                (
                    f'__attribute__((visibility("hidden"))) {result} VKAPI_CALL {sym}({params}) {{',
                    f"    PFN_{name} f = (PFN_{name})atomic_load(&targets[{slot}]);",
                    "    if (!f) __builtin_trap();",
                    *code,
                    "}",
                    f'_Static_assert(__builtin_types_compatible_p(__typeof__(&{sym}), PFN_{name}),"{name}");',
                )
            )
            declarations.append(f"    fn {sym}();")
            addresses.append(f"        {slot + 3} => Some({sym}),")
    declarations.append("}")
    addresses.extend(["        _ => None,", "    }", "}"])
    (work / "dispatch.inc").write_text("\n".join(c) + "\n")
    (work / "entry.rs").write_text(
        (LOCAL / "entry.rs").read_text() + "\n".join(declarations + addresses) + "\n"
    )
    obj = work / "calls.o"
    subprocess.run(
        [
            *CC,
            "-I",
            work,
            "-Os",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-fvisibility=hidden",
            "-c",
            LOCAL / "calls.c",
            "-o",
            obj,
        ],
        check=True,
    )
    return obj


def native_sources(work, source, bridge):
    # Start from materialized, pinned git patches. Keep the normal host,
    # Android and upstream C/Rust code untouched, including the compiler.
    generated = work / "overlay"
    if not generated.exists():
        with tempfile.TemporaryDirectory(dir=work) as temp:
            out = Path(temp)
            lib = out / "metal-hyper"
            am = out / "bridge"
            shutil.copytree(
                source, lib, ignore=shutil.ignore_patterns(".git", "target")
            )
            shutil.copytree(bridge.parent, am)
            entry = lib / "crates/metal2vulkan-runtime/src/instance.rs"
            raw = entry.read_text()
            begin = raw.index("const LOADER_NAMES:")
            finish = raw.index("/// The names of the instance extensions", begin)
            require(
                raw[begin:finish].count("unsafe fn load(") == 1,
                "Vulkan entry source changed",
            )
            raw = (
                raw[:begin]
                + """mod plz_abi {
    include!(env!("PLZ_VK_ENTRY"));
}
use plz_abi::load;

"""
                + raw[finish:]
            )
            entry.write_text(raw)
            replace(
                am / "NativeMetalBridge.rs",
                [
                    (
                        "let device = match open(loader, cache) {\n        Ok((device, _registry)) => device,",
                        """// Registry::bind stores a Weak. Hold the strong owner for every
    // self-test stage, as NmbDevice does for normal Metal commands.
    let (device, _registry) = match open(loader, cache) {
        Ok(pair) => pair,""",
                        1,
                    ),
                    (
                        'type Mark = Option<unsafe extern "C" fn(u32)>;',
                        'mod plz_abi { include!(env!("PLZ_CALLBACKS")); }\ntype Mark = Option<unsafe extern "C" fn(u32)>;',
                        1,
                    ),
                    (
                        "unsafe { mark(marker) };",
                        "unsafe { plz_abi::plz_call_mark(mark, marker) };",
                        1,
                    ),
                    (
                        "move || start()",
                        "move || unsafe { plz_abi::plz_call_start(start) }",
                        1,
                    ),
                ],
            )
            replace(
                am / "NativeMetalTrace.rs",
                [
                    (
                        "hook(39, id, stage as u64, arg as u64);",
                        "unsafe { crate::plz_abi::plz_call_diagnostic(*hook, 39, id, stage as u64, arg as u64) };",
                        1,
                    )
                ],
            )
            replace(
                am / "NativeMetalObjects.rs",
                [
                    (
                        "unsafe { release(context.0, pointer.as_ptr() as *mut c_void, length) }",
                        "unsafe { crate::plz_abi::plz_call_release(release, context.0, pointer.as_ptr() as *mut c_void, length) }",
                        1,
                    ),
                    (
                        "unsafe { rel(self.owner) };",
                        "unsafe { crate::plz_abi::plz_call_context(rel, self.owner) };",
                        1,
                    ),
                    (
                        "handler(context.0);",
                        "unsafe { crate::plz_abi::plz_call_context(handler, context.0) };",
                        2,
                    ),
                    (
                        "handler(context.0, reached)",
                        "unsafe { crate::plz_abi::plz_call_event(handler, context.0, reached) }",
                        1,
                    ),
                ],
            )
            replace(
                am / "NativeMetalYCbCr.rs",
                [
                    (
                        "(self.func)(self.context as *const c_void)",
                        "crate::plz_abi::plz_call_seed(self.func, self.context as *const c_void)",
                        1,
                    )
                ],
            )
            out.rename(generated)
    return generated / "metal-hyper", generated / "bridge" / bridge.name


def configure(work, source, bridge, env):
    files = [
        Path(__file__),
        *sorted(LOCAL.iterdir()),
        HEADER,
    ]
    identity = hashlib.sha256(b"".join(f.read_bytes() for f in files if f.is_file()))
    for tree in (source, bridge.parent.parent):
        identity.update(subprocess.check_output(["git", "write-tree"], cwd=tree))
    key = identity.hexdigest()[:16]
    folder = work / "ffi"
    folder.mkdir(exist_ok=True)
    generated = folder / key
    generated.mkdir(exist_ok=True)
    # Share this immutable standard-library source among the two native
    # builds, independent of the translation and observer revisions.
    sdk = Path(os.environ["EXT"]) / "ffi-std" / digest(LOCAL / "pthread.rs")[:16]
    sdk.mkdir(parents=True, exist_ok=True)
    rustc = std_source(sdk)
    obj = dispatch(generated)
    src, lib = native_sources(generated, source, bridge)
    env.update(
        RUSTC=str(rustc),
        PLZ_CALLBACKS=str(LOCAL / "callbacks.rs"),
        PLZ_VK_ENTRY=str(generated / "entry.rs"),
    )
    return src, lib, obj, key, target_file(rustc, generated)

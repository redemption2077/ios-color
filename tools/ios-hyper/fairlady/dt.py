"""PLZ110 vendor_boot DTB extraction and FDT checks using upstream libfdt."""
import ctypes as c
import os
import struct
from sources import REF

FDT = 0xd00dfeed
# dtc's Makefile names the shared library after the host OS: macOS builds
# libfdt.dylib, Linux and WSL build libfdt.so. Both are produced by the same
# `make libfdt` step in ios-hyper-build.sh.
libfdt = REF / 'dtc/libfdt' / ('libfdt.dylib' if os.uname().sysname == 'Darwin' else 'libfdt.so')
lib = c.CDLL(str(libfdt))
ptr = c.c_void_p
i32 = c.c_int


def bind(name, result, *args):
    fn = getattr(lib, "fdt_"+name)
    fn.argtypes, fn.restype = list(args), result
    return fn


check_full = bind("check_full", i32, ptr, c.c_size_t)
path_offset = bind("path_offset", i32, ptr, c.c_char_p)
getprop = bind("getprop", ptr, ptr, i32, c.c_char_p, ptr)
strerror = bind("strerror", c.c_char_p, i32)


def check(value):
    if value < 0:
        raise ValueError(strerror(value).decode())
    return value


def split(data):
    """Iterate over the concatenated Qualcomm DTBs in vendor_boot."""
    if len(data) < 40:
        raise ValueError("short tree")
    pos = 0
    while pos < len(data):
        if data[pos] == 0:
            pos += 1
            continue
        magic, size = struct.unpack_from(">II", data, pos)
        if magic != FDT or not 40 <= size <= len(data)-pos:
            raise ValueError(f"bad FDT at {pos:#x}")
        yield Tree(data[pos:pos+size])
        pos += size


class Tree:
    def __init__(self, data):
        self.nodes = {}
        self.data = data
        check(check_full(self.data, len(data)))

    def node(self, path):
        if path not in self.nodes:
            self.nodes[path] = check(path_offset(self.data, path.encode()))
        return self.nodes[path]

    def prop(self, path, key):
        n = i32()
        p = getprop(self.data, self.node(path), key.encode(), c.byref(n))
        if n.value == -1:
            return None
        check(n.value)
        return c.string_at(p, n.value)

    def cells(self, path, key):
        blob = self.prop(path, key) or b''
        return list(struct.unpack(f">{len(blob)//4}I", blob))


def vendor_dtbs(path):
    """Read only the DTB collection of an Android v4 vendor_boot."""
    with path.open("rb") as f:
        raw = f.read(4096)
        if len(raw) != 4096 or raw[:8] != b"VNDRBOOT":
            raise ValueError("unknown vendor_boot container")
        version, page = struct.unpack_from("<II", raw, 8)
        ramdisk, = struct.unpack_from("<I", raw, 24)
        hsize, size = struct.unpack_from("<II", raw, 2096)
        if version != 4 or hsize != 2128 or page not in (2048, 4096, 8192, 16384, 65536):
            raise ValueError("unsupported vendor_boot header or page size")
        offset = ((hsize + page - 1) // page + (ramdisk + page - 1) // page) * page
        if not 40 <= size <= 128 * 1024 * 1024 or offset + size > path.stat().st_size:
            raise ValueError("invalid vendor DTB bounds")
        f.seek(offset)
        return list(split(f.read(size)))

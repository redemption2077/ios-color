"""Read the manifest and the three 24A437 restore volumes."""

import hashlib
import os
from pathlib import Path
import plistlib
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile

from sources import ROOT

DEST = ROOT / "private/24A437"
TREE = "Firmware/all_flash/DeviceTree.n104ap.im4p"
SHA = "e6975490354ada847d76141b15b6e397828f737266f47cc04f7da57fe3ee904f"
VOL = DEST / "volumes"
SYSTEM = "Cryptex1,SystemOS"
APP = "Cryptex1,AppOS"


def require(value, msg):
    if not value:
        raise ValueError(msg)


def digest(path, algorithm="sha256"):
    with path.open("rb") as f:
        return hashlib.file_digest(f, algorithm).hexdigest()


def manifest(archive):
    """Validate the manifest/device tree and keep those small inputs."""
    if not isinstance(archive, zipfile.ZipFile):
        with zipfile.ZipFile(archive) as opened:
            return manifest(opened)
    data = archive.read("BuildManifest.plist")
    m = plistlib.loads(data)
    require(m["ProductBuildVersion"] == "24A437" and m["ProductVersion"] == "27.0", "iOS version")
    choices = [v for v in m["BuildIdentities"] if v["Info"]["DeviceClass"] == "n104ap"]
    require(choices and "iPhone12,1" in m["SupportedProductTypes"], "n104ap")
    files = choices[0]["Manifest"]
    dt = archive.read(TREE)
    require(hashlib.sha384(dt).digest() == files["DeviceTree"]["Digest"], "DeviceTree")
    for name, raw in (("BuildManifest.plist", data), (Path(TREE).name, dt)):
        p = DEST / name
        if p.exists():
            require(p.read_bytes() == raw, "IPSW mismatch " + name)
        else:
            p.write_bytes(raw)
    return files


def volumes(ipsw):
    with zipfile.ZipFile(ipsw) as archive:
        files = manifest(archive)
        for name in ("OS", SYSTEM, APP):
            entry = files[name]
            member = entry["Info"]["Path"]
            require(re.fullmatch(r"[\d-]+\.dmg(?:\.aea)?", member), "bad member")
            path = VOL / member.removesuffix(".aea")
            if not path.exists():
                # Same archive reader and default public restore assets as darwin/tools/unpack.sh.
                with tempfile.TemporaryDirectory(dir=VOL) as tmp:
                    src = Path(tmp) / member
                    with archive.open(member) as reader, src.open("wb") as writer:
                        shutil.copyfileobj(reader, writer, 8 << 20)
                    if member.endswith(".aea"):
                        subprocess.run(
                            ["ipsw", "fw", "aea", src, "-o", tmp],
                            cwd=tmp,
                            env=dict(os.environ, HOME=tmp, TMPDIR=tmp),
                            check=True,
                            stdout=subprocess.DEVNULL,
                            stderr=subprocess.DEVNULL,
                        )
                    raw = Path(tmp) / path.name
                    require(digest(raw, "sha384") == entry["Digest"].hex(), "wrong decoded " + name)
                    raw.replace(path)
            else:
                require(digest(path, "sha384") == entry["Digest"].hex(), "wrong decoded " + name)
            print("Manifest SHA384", name, path.stat().st_size, flush=True)
            yield name, path, entry["Digest"].hex()


def skeleton(path):
    """Generate the small /private/var template without keeping the full APFS listing."""
    with tempfile.NamedTemporaryFile(dir=VOL) as listing:
        subprocess.run(["7zz", "l", "-tAPFS", "-slt", path], stdout=listing, check=True)
        data = subprocess.check_output([sys.executable, ROOT / "darwin/tools/mkvarskel.py", listing.name])
    require(50 < len(data.splitlines()) and len(data) < 16384, "init/var.skel size")
    for line in data.decode().splitlines():
        fields = line.split("\t")
        require(
            fields[0] in ("d", "l")
            and fields[-1].startswith("/private/var/")
            and ".." not in Path(fields[-1]).parts,
            "unexpected writable path",
        )
    return data

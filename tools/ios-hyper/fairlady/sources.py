#!/usr/bin/env python3
"""Fetch the exact public inputs, deliberately leaving reference checkouts unmodified."""
import argparse
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[3]
REF = ROOT / "upstream"
REPOS = {
    "Mu-Silicium": ("Project-Silicium/Mu-Silicium", "7a2ada19841a129f86fb791c0b9a710436c849a4"),
    "mu_basecore": ("microsoft/mu_basecore", "3c9c7b2e211e62d2a954ad760a36fe05adc43aa3"),
    "mu_plus": ("microsoft/mu_plus", "b8d46c71610318e36a661819e1e3c0b8bdda413a"),
    "mu_oem_sample": ("microsoft/mu_oem_sample", "b70b4b7bb02c43bf9db2172dfb3ed0457e2361d6"),
    "mu-brotli": ("google/brotli", "e230f474b87134e8c6c85b630084c612057f253e"),
    "mu-libfdt": ("devicetree-org/pylibfdt", "cfff805481bdea27f900c32698171286542b8d3c"),
    "mu-syst": ("MIPI-Alliance/public-mipi-sys-t", "370b5944c046bab043dd8b133727b2135af7747a"),
    "mu-oniguruma": ("kkos/oniguruma", "4ef89209a239c1aea328cf13c05a2807e5c146d1"),
    "dtc": ("dgibson/dtc", "2d10aa2afe35527728db30b35ec491ecb6959e5c"),
    "metal-hyper": ("steelbrain/metal2vulkan", "13d88d6e636b3b8052906604d8ec29a11eb212ec"),
    "AdrenoMetal": ("UniXNU/AdrenoMetal", "bfb49d4e7230e03898a51dea0d51c2ba79e69645"),
    "Adreno740": ("UniXNU/Adreno740", "6fa7bae2a5b3b523e790eb3e0348af4d98969e4d"),
    "mesa": ("https://gitlab.freedesktop.org/mesa/mesa.git", "85fda3b36405bcaea8bffc64aa4f2651dc90770d"),
}


def git(name):
    REF.mkdir(exist_ok=True)
    path = REF / name
    repo, sha = REPOS[name]
    url = repo if repo.startswith("https://") else f"https://github.com/{repo}.git"
    if not (path / ".git").is_dir():
        if path.exists():
            raise ValueError(f"refusing to replace {path}")
        subprocess.run(["git", "init", "-q", path], check=True)
    if not (path / ".git/refs/heads").is_dir():
        raise ValueError(f"invalid checkout {path}")
    rev = subprocess.run(["git", "-C", path, "rev-parse", "-q", "--verify", "HEAD"],
                         stdout=subprocess.PIPE, text=True).stdout.strip()
    if not rev:
        subprocess.run(["git", "-C", path, "fetch", "--no-tags", "--depth=1", url, sha], check=True)
        subprocess.run(["git", "-C", path, "checkout", "-q", "--detach", sha], check=True)
    if subprocess.check_output(["git", "-C", path, "rev-parse", "HEAD"], text=True).strip() != sha:
        raise ValueError(f"{path} must be at {sha}")
    subprocess.run(["git", "-C", path, "diff", "--exit-code", "--quiet", "HEAD"], check=True)
    print(name, sha, flush=True)
    return path


if __name__ == "__main__":
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("source", choices=REPOS, nargs="+")
    for name in args.parse_args().source:
        git(name)

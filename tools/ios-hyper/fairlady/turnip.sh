#!/bin/bash
# Developer build: arm64 Mach-O for the ios-hyper ABI, no header edits or resigning.
set -euo pipefail
cd "$(dirname "$0")/../../.."
export PATH="$PWD/.tools/bison/bin:$PWD/.venv/bin:$PATH" PYTHONNOUSERSITE=1
# shellcheck source=host.sh
source "$PWD/tools/ios-hyper/fairlady/host.sh"
python3 tools/ios-hyper/fairlady/sources.py mesa Adreno740
root=$PWD
d=$EXT/turnip
target=arm64-apple-ios16.0
if [ "${1:-}" = --arm64e ]; then
    d=$EXT/turnip-arm64e
    target=arm64e-apple-ios27.0
fi
mkdir -p "$d"
if [ ! -d "$d/mesa/.git" ]; then
    git clone --quiet --no-checkout upstream/mesa "$d/mesa"
    git -C "$d/mesa" checkout -q --detach 85fda3b36405bcaea8bffc64aa4f2651dc90770d
fi
patch="$root/external/turnip/mesa-85fda3b-popsicle.patch"
if git -C "$d/mesa" diff --quiet HEAD; then git -C "$d/mesa" apply "$patch"; fi
# The initial public build generated this one header as an untracked
# file. Upgrade only that exact copy, preserving hand-edited checkouts.
transport=src/freedreno/vulkan/tu_knl_darwin_redwood.h
if [ -f "$d/mesa/$transport" ] && [ "$(git -C "$d/mesa" hash-object "$transport")" = d4d7456fcb0c2ca70c990983d4370828a91b6713 ]; then
    git -C "$d/mesa" apply --reverse --check --exclude="$transport" "$patch"
    scratch=$(mktemp -d)
    trap 'rm -rf "$scratch"' EXIT
    git -C "$scratch" apply --no-index --include="$transport" "$patch"
    mv "$scratch/$transport" "$d/mesa/$transport"
fi
git -C "$d/mesa" apply --reverse --check "$patch"
sdk=$FL_DARWIN_SDK
cat > "$d/ios.cross" <<CROSS
[binaries]
c = ['$FL_DARWIN_CC', '-target', '$target', '-isysroot', '$sdk']
cpp = ['$FL_DARWIN_CXX', '-target', '$target', '-isysroot', '$sdk', '-stdlib=libc++']
objc = ['$FL_DARWIN_CC', '-target', '$target', '-isysroot', '$sdk']
ar = '$FL_DARWIN_AR'
ranlib = '$FL_DARWIN_RANLIB'
strip = '$FL_DARWIN_STRIP'
pkg-config = 'false'
[built-in options]
c_args = ['-DRW_SERVICE="HakiosGPU"', '-fstack-protector-strong']
cpp_args = ['-DRW_SERVICE="HakiosGPU"', '-fstack-protector-strong']
c_link_args = ['--ld-path=$DARWIN_LD']
cpp_link_args = ['--ld-path=$DARWIN_LD']
objc_link_args = ['--ld-path=$DARWIN_LD']
[host_machine]
system = 'darwin'
cpu_family = 'aarch64'
cpu = 'arm64'
endian = 'little'
[properties]
needs_exe_wrapper = true
CROSS
id=$( (cd "$d/mesa" && git rev-parse HEAD && git -c core.abbrev=9 diff --no-color) | fl_sha256 | cut -c1-40)
meson setup "$d/obj" "$d/mesa" --cross-file "$d/ios.cross" --wrap-mode=nodownload \
    -Dgallium-drivers= -Dvulkan-drivers=freedreno -Dfreedreno-kmds=darwin "-Dtu-darwin-abi-dir=$root/upstream/Adreno740" \
    -Dplatforms=macos -Dglx=disabled -Degl=disabled -Dgbm=disabled -Dopengl=false -Dgles1=disabled \
    -Dgles2=disabled -Dllvm=disabled -Dxmlconfig=disabled -Dshader-cache=enabled \
    -Dtools= -Dbuild-tests=false -Dvideo-codecs= -Dvulkan-layers= -Dlibunwind=disabled -Dlmsensors=disabled \
    -Dvalgrind=disabled -Dexpat=disabled -Dzstd=disabled -Dbuildtype=release -Db_ndebug=true \
    -Dtu-builtin-source-id=hakios -Dtu-builtin-pack-header= -Dtu-build-id="$id"
ninja -j "${JOBS:-5}" -C "$d/obj" src/freedreno/vulkan/libvulkan_freedreno.dylib
python3 tools/ios-hyper/fairlady/turnip_link.py "$@"

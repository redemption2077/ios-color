#!/bin/bash
# Link the ios-hyper Metal plug-in against the real transport and the current Xcode SDK.
set -euo pipefail
cd "$(dirname "$0")/../../.."
export PATH="$PWD/.tools/bison/bin:$PWD/.venv/bin:$PATH"
export IOS_ARCH=arm64
export JOBS=${JOBS:-5}
# shellcheck source=host.sh
source "$PWD/tools/ios-hyper/fairlady/host.sh"
export DARWIN_SDK=$FL_DARWIN_SDK
MESA_AR=$FL_DARWIN_AR
MESA_RANLIB=$FL_DARWIN_RANLIB
MESA_STRIP=$FL_DARWIN_STRIP
export DARWIN_SDK MESA_AR MESA_RANLIB MESA_STRIP
M="$PWD/components/metal/plugin"
V="$EXT/gpu-hyper"
T="$EXT/turnip"
arch=arm64-apple-ios17.0
sign=()
if [ "${1:-}" = --arm64e ]; then
    export IOS_ARCH=arm64e XNU_SDK_VERSION=27.0
    V="$EXT/gpu-arm64e"
    T="$EXT/turnip-arm64e"
    arch=arm64e-apple-ios27.0
    sign=("-Wl,-adhoc_codesign")
    # The upstream Makefile writes to the same out/ios directory for
    # both architectures. Use a separate staging area for the native one.
    mkdir -p "$V/plugin-src"
    tar -c -C "$M" Makefile tools src include plugin tests/fixtures | tar -x -C "$V/plugin-src"
    M="$V/plugin-src"
fi
A="$V/AdrenoMetal"
B="$XNUDEPS/build/mesa"
mkdir -p "$B"
[ -e "$B/venv" ] || ln -s "$PWD/.venv" "$B/venv"
target=(-target "$arch" -isysroot "$DARWIN_SDK")
"$FL_DARWIN_CXX" "${target[@]}" -O2 -std=c++17 -fobjc-arc -Wno-deprecated-declarations \
    -include external/metal2vulkan/ios16-compat.h -include "$A/ios16-compat-bfb49d4.h" \
    -I "$A" -I "$T/mesa/include" -x objective-c++ -c "$A/NativeBridgeMetalFrontend.mm" -o "$V/frontend.o"
bash "$M/tools/mk-mesa.sh"
make -s -B -C "$M" out/ios/libhakios-metal.a MESA=1 DEVICE_ONLY=1 IOS_ARCH="$IOS_ARCH" XNUDEPS="$XNUDEPS" HAKIOS="$PWD" \
    IOS_CXX="$FL_DARWIN_CXX ${target[*]}" IOS_AR="$FL_DARWIN_AR rcs"
libs=$(make -s -C "$M" -f /dev/stdin IOS_ARCH="$IOS_ARCH" XNUDEPS="$XNUDEPS" print <<'MK'
include tools/compiler.mk
print:
	@echo $(HAKIOS_METAL_IOS_MESA_LIBS)
MK
)
"$FL_DARWIN_CC" "${target[@]}" --ld-path="$DARWIN_LD" -O1 -Wno-deprecated-declarations -Xclang -target-feature -Xclang +pauth \
    -bundle -framework Foundation -framework IOKit -framework IOSurface -framework Metal -framework CoreFoundation -lobjc \
    -I"$M/include" -I"$M/plugin" -o "$V/HakiosMetal" "$M/plugin/HakiosMetalCA.m" "$M/plugin/ca_paths.c" \
    "$M/plugin/mtlb_llvm35_upgrade.c" "$M/out/ios/libhakios-metal.a" $libs "$V/frontend.o" "$V/libhyper.a" -lc++ -Wl,-dead_strip ${sign[@]+"${sign[@]}"}
file "$V/HakiosMetal"

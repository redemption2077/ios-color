# shellcheck shell=bash
# Sourced by ios-hyper-build.sh. Only board-specific steps differ. The
# normal init, launch jobs, libraries and system image are shared.
export NATIVE_ARM64E=1 XNU_ARCH=arm64e TOOLCHAIN=apple
export PATH="$REPO/.tools/bin:$REPO/.tools/bison/bin:$PATH"
if [ -x "$REPO/.tools/cargo/bin/rustup" ]; then
	export RUSTUP_HOME="$REPO/.tools/rustup" CARGO_HOME="$REPO/.tools/cargo"
	export PATH="$CARGO_HOME/bin:$PATH"
fi
export THEOS=${THEOS:-$REPO/.tools/theos}
export LDID=${LDID:-$(command -v ldid || true)}
export DARWIN_LD=${DARWIN_LD:-$(/usr/bin/xcrun --find ld)}
export XNU_SRC=${XNU_SRC:-$WORK/xnu} XNUDEPS=${XNUDEPS:-$WORK/xnu-deps}
export EXT=${EXT:-$WORK/external} FW_DIR="$PHONE/fw"
case "$EXT" in /*) ;; *) export EXT="$PWD/$EXT" ;; esac
export KCONFIG_FRAGMENTS="fairlady.config"
export XDG_CONFIG_HOME=${XDG_CONFIG_HOME:-$REPO/private/PLZ110/config}
export DYLD_PLAIN_MAX=${DYLD_PLAIN_MAX:-44}
export FACEID_V165=${FACEID_V165:-none}
FL_PY=$REPO/.venv/bin/python3
FL=$REPO/tools/ios-hyper/fairlady/build.py
IPSW=${IPSW:-$REPO/private/24A437/iPhone12,1_27.0_24A437_Restore.ipsw}
PHONE_PULL=${PHONE_PULL:-$WORK/coloros}

fairlady_check() {
	[ "$(uname -s)" = Darwin ] || die "fairlady uses the native Xcode toolchain"
	for t in git python3 xcrun clang make bison flex ldid gawk zstd xz sha256sum ipsw 7zz curl rustup; do
		command -v "$t" >/dev/null || die "missing $t"
	done
	[ -d "$THEOS/sdks/iPhoneOS16.5.sdk" ] || die "missing theos iPhoneOS16.5.sdk"
	[ -x "$FL_PY" ] && [ -x "$REPO/.tools/edk/bin/python3" ] || die "see Documentation/fairlady.md for the two Python environments"
	"$FL_PY" -c 'import llvmlite, ziglang, mesonbuild' || die "install the fairlady Python requirements"
	rustup run 1.99.1 rustc --version >/dev/null || die "missing Rust 1.99.1"
	rustup run nightly-2026-12-25 rustc --version >/dev/null || die "missing Rust nightly-2026-12-25"
	[ -f "$IPSW" ] && [ -f "$PHONE_PULL/device" ] || die "need 24A437 IPSW and pull-phone.sh output"
	[ "$(cat "$PHONE_PULL/device")" = fairlady ] || die "wrong phone for BOARD=fairlady"
}

fairlady_kernel() {
	PEACH_OBJECT='' TELE_OIS_FW='' JOBS=${BUILD_JOBS:-5} bash "$REPO/kernel/build.sh"
	cp -L "$XNU_SRC/BUILD/obj/mach.development.bcm2837" "$B/kernel"
	cp "$XNU_SRC/BUILD/obj/hakios-arch" "$B/hakios-arch"
}

fairlady_external() {
	# The two actual target architectures are built separately. Keep the
	# arm64e input untouched; it cannot be relabelled as generic arm64.
	(cd "$REPO" && "$FL_PY" "$FL" graphics "$WORK")
	[ -f "$EXT/osmesa/out/libOSMesa.8.dylib" ] || bash "$REPO/external/osmesa/build.sh"
	bash "$REPO/darwin/userland/opengl27.sh"
	bash "$REPO/external/procursus/build.sh"
}

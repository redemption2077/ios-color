# shellcheck shell=bash
# Sourced by ios-hyper-build.sh. Only board-specific steps differ. The
# normal init, launch jobs, libraries and system image are shared.
export NATIVE_ARM64E=1 XNU_ARCH=arm64e
# macOS links arm64e with Xcode's ld64. Linux and WSL use theos' cctools
# ld64: ld64.lld still lacks the arm64e bind opcodes this port needs.
if [ "$(uname -s)" = Darwin ]; then
	export TOOLCHAIN=${TOOLCHAIN:-apple}
else
	export TOOLCHAIN=${TOOLCHAIN:-cctools}
fi
export PATH="$REPO/.tools/bin:$REPO/.tools/bison/bin:$PATH"
if [ -x "$REPO/.tools/cargo/bin/rustup" ]; then
	export RUSTUP_HOME="$REPO/.tools/rustup" CARGO_HOME="$REPO/.tools/cargo"
	export PATH="$CARGO_HOME/bin:$PATH"
fi
export THEOS=${THEOS:-$REPO/.tools/theos}
export XNU_SRC=${XNU_SRC:-$WORK/xnu} XNUDEPS=${XNUDEPS:-$WORK/xnu-deps}
export EXT=${EXT:-$WORK/external} FW_DIR="$PHONE/fw"
case "$EXT" in /*) ;; *) export EXT="$PWD/$EXT" ;; esac
export KCONFIG_FRAGMENTS="fairlady.config"
# The identity seed is per phone. A build keeps it under WORK. An old seed
# under private/PLZ110/config belongs to the builds that already carry it;
# migrate it only for a WORK whose image proves that dependency. A new WORK
# never silently inherits it. Set XDG_CONFIG_HOME explicitly to adopt a seed.
fl_work_uses_identity() {
	local seed=$1 f
	for f in "$WORK"/out/boot*.img "$WORK"/boot/boot_b.img "$WORK"/boot/base.img; do
		[ -f "$f" ] && [ ! -L "$f" ] || continue
		LC_ALL=C grep -a -q -F "identity=$seed" "$f" 2>/dev/null && return 0
	done
	return 1
}

if [ -z "${XDG_CONFIG_HOME:-}" ]; then
	if [ -f "$WORK/hakios/identity/fairlady" ]; then
		XDG_CONFIG_HOME=$WORK
	elif [ -f "$REPO/private/PLZ110/config/hakios/identity/fairlady" ]; then
		legacy_identity=$REPO/private/PLZ110/config/hakios/identity/fairlady
		legacy_seed=$(cat "$legacy_identity")
		if [ "${#legacy_seed}" = 16 ] && [ ! -L "$WORK/out" ] && [ ! -L "$WORK/boot" ] &&
			fl_work_uses_identity "$legacy_seed"; then
			mkdir -p "$WORK/hakios/identity"
			cp "$legacy_identity" "$WORK/hakios/identity/fairlady"
			chmod 600 "$WORK/hakios/identity/fairlady"
			XDG_CONFIG_HOME=$WORK
			echo "fairlady: kept this WORK's existing identity seed (migrated from private/PLZ110/config)" >&2
		else
			XDG_CONFIG_HOME=$WORK
			echo "fairlady: $WORK gets its own identity seed; the legacy private/PLZ110/config seed is not reused. Set XDG_CONFIG_HOME to adopt it deliberately." >&2
		fi
	else
		XDG_CONFIG_HOME=$WORK
	fi
	export XDG_CONFIG_HOME
fi
export DYLD_PLAIN_MAX=${DYLD_PLAIN_MAX:-44}
export FACEID_V165=${FACEID_V165:-none}
FL_PY=$REPO/.venv/bin/python3
FL=$REPO/tools/ios-hyper/fairlady/build.py
IPSW=${IPSW:-$REPO/private/24A437/iPhone12,1_27.0_24A437_Restore.ipsw}
PHONE_PULL=${PHONE_PULL:-$WORK/coloros}

# Resolve the host's Darwin compiler and ld64. On macOS these are Xcode's;
# on Linux/WSL they are LLVM's compiler plus theos' cctools.
# shellcheck source=host.sh
source "$REPO/tools/ios-hyper/fairlady/host.sh"
export LDID DARWIN_LD

fairlady_check() {
	case "$FL_HOST_OS" in
	Darwin) ;;
	Linux) [ "$FL_DARWIN_CODESIGN_KIND" = rcodesign ] && [ -x "$FL_DARWIN_CODESIGN" ] ||
		die "rcodesign is needed on Linux/WSL to sign the Control Center bundle (see Documentation/fairlady.md)";;
	*) die "fairlady builds on macOS, Linux or Windows WSL 2 (this host is $FL_HOST_OS)";;
	esac
	for t in git python3 clang make bison flex gawk zstd xz curl unzip rustup cargo ipsw sha256sum; do
		command -v "$t" >/dev/null || die "missing $t"
	done
	[ "$FL_HOST_OS" != Linux ] || command -v lld-link >/dev/null ||
		die "missing lld-link for the loader (Ubuntu package lld)"
	[ -x "$FL_DARWIN_CC" ] && [ -x "$FL_DARWIN_CXX" ] && [ -x "$FL_DARWIN_AR" ] &&
		[ -x "$FL_DARWIN_NM" ] && [ -x "$FL_DARWIN_LIPO" ] ||
		die "no complete Darwin compiler/binutils set (Documentation/fairlady.md: host setup)"
	[ -x "$DARWIN_LD" ] || die "no ld64 at ${DARWIN_LD:-<unset>} (macOS: Xcode; Linux: theos' cctools)"
	[ -d "$FL_DARWIN_SDK/usr/include" ] || die "missing the iPhoneOS16.5 SDK at ${FL_DARWIN_SDK:-<unset>} (theos' sdks/)"
	[ -n "$LDID" ] && [ -x "$LDID" ] || die "missing ldid (theos' toolchain has one, or LDID=FILE)"
	[ -n "$FL_7Z" ] || die "missing 7-Zip (7zz on macOS, 7z on Linux)"
	[ -f "$IPSW" ] && [ -f "$PHONE_PULL/device" ] || die "need the 24A437 IPSW and pull-phone.sh output"
	[ "$(cat "$PHONE_PULL/device")" = fairlady ] || die "wrong phone for BOARD=fairlady"
	[ -x "$FL_PY" ] || die "no Python environment at $FL_PY (see Documentation/fairlady.md)"
	if [ "$FL_HOST_OS" = Darwin ]; then
		[ -x "$REPO/.tools/edk/bin/python3" ] || die "no Mu Python environment at .tools/edk (see Documentation/fairlady.md)"
	fi
	"$FL_PY" -c 'import llvmlite, ziglang, mesonbuild' || die "install the fairlady Python requirements"
	rustup run 1.99.1 rustc --version >/dev/null || die "missing Rust 1.99.1"
	rustup run nightly-2026-12-25 rustc --version >/dev/null || die "missing Rust nightly-2026-12-25"
	rustup component list --toolchain nightly-2026-12-25 --installed 2>/dev/null | grep '^rust-src' > /dev/null ||
		die "missing rust-src for Rust nightly-2026-12-25"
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

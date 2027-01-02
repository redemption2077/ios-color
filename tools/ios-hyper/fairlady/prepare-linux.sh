#!/bin/bash
# tools/ios-hyper/fairlady/prepare-linux.sh --check | --install
#
# Fairlady's Linux/WSL 2 host tools for Ubuntu 26.04 or newer. --check
# changes nothing and prints one "ok NAME" or "missing NAME (why)" line per
# requirement; --install adds only what is missing. On Windows run this
# inside WSL 2's Ubuntu, from the repository, with your normal user.
set -uo pipefail
MODE=${1:-}
[ "$MODE" = --check ] || [ "$MODE" = --install ] ||
	{ echo "usage: prepare-linux.sh --check | --install" >&2; exit 2; }
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
export THEOS=${THEOS:-$ROOT/.tools/theos}
export LLVM=${LLVM:-/usr/lib/llvm-21/bin}
BIN=$HOME/.local/bin
export PATH=$ROOT/.venv/bin:$BIN:$HOME/.cargo/bin:$PATH
RUST=1.99.1
NIGHTLY=nightly-2026-12-25
IPSW_VERSION=3.1.762
RCODESIGN_VERSION=0.29.0
die() { echo "prepare-linux: $*" >&2; exit 1; }
PREP_TMP=
trap 'if [ -n "${PREP_TMP:-}" ]; then rm -rf "$PREP_TMP"; fi' EXIT

PACKAGES="build-essential git curl ca-certificates python3 python3-venv python3-dev python3-pip
	make cmake ninja-build pkg-config clang lld llvm clang-21 lld-21 llvm-21
	bison flex gawk zstd xz-utils 7zip unzip rsync fakeroot
	binutils-aarch64-linux-gnu libssl-dev liblzfse1 zlib1g-dev perl autoconf automake m4
	uuid-dev glslang-tools spirv-tools mono-devel libncurses-dev libcrypt-dev"

missing_packages() {
	local p
	for p in $PACKAGES; do
		dpkg-query -W -f='${Status}' "$p" 2>/dev/null | grep 'ok installed' > /dev/null || printf ' %s' "$p"
	done
}
at_least() { [ "$(printf '%s\n%s\n' "$1" "$2" | sort -V | head -1)" = "$1" ]; }
has_ubuntu() {
	# shellcheck source=/dev/null
	. /etc/os-release 2>/dev/null || return 1
	[ "${ID:-}" = ubuntu ] && at_least 26.04 "${VERSION_ID:-0}"
}
has_llvm() {
	local t
	for t in clang clang++ lld ld64.lld llvm-ar llvm-ranlib llvm-nm llvm-strip llvm-lipo llvm-otool llvm-install-name-tool; do
		[ -x "$LLVM/$t" ] || return 1
	done
}
has_toolchain() { [ -x "$THEOS/toolchain/linux/iphone/bin/ld" ]; }
has_sdk() { [ -f "$THEOS/sdks/iPhoneOS16.5.sdk/SDKSettings.plist" ]; }
has_ldid() { [ -x "$THEOS/toolchain/linux/iphone/bin/ldid" ] || command -v ldid > /dev/null; }
has_7z() { command -v 7z > /dev/null; }
has_lldlink() { command -v lld-link > /dev/null; }
has_ipsw() {
	command -v ipsw > /dev/null && at_least 3.1.746 "$(ipsw version 2>/dev/null | grep -o -E '[0-9]+\.[0-9]+\.[0-9]+' | head -1)"
}
has_rust() {
	command -v rustup > /dev/null &&
		rustup run "$RUST" rustc --version > /dev/null 2>&1 &&
		rustup target list --toolchain "$RUST" --installed 2>/dev/null | grep -x aarch64-apple-ios > /dev/null
}
has_nightly() {
	rustup run "$NIGHTLY" rustc --version > /dev/null 2>&1 &&
		rustup component list --toolchain "$NIGHTLY" --installed 2>/dev/null | grep '^rust-src' > /dev/null
}
has_python() {
	[ -x "$ROOT/.venv/bin/python3" ] &&
		"$ROOT/.venv/bin/python3" -c 'import llvmlite, ziglang, mesonbuild' > /dev/null 2>&1
}
has_edk() {
	[ -x "$ROOT/.tools/edk/bin/python3" ] &&
		"$ROOT/.tools/edk/bin/python3" -c 'import edk2toolext, edk2toollib' > /dev/null 2>&1
}
has_rcodesign() {
	command -v rcodesign > /dev/null &&
		rcodesign --version 2>/dev/null | grep "apple-codesign $RCODESIGN_VERSION" > /dev/null
}

check() {
	local bad=0 p
	tell() { if "$1"; then echo "ok $2"; else echo "missing $2 ($3)"; bad=1; fi; }
	tell has_ubuntu ubuntu "Ubuntu 26.04 or newer (LLVM 21 is used)"
	tell has_llvm llvm "$LLVM (apt: clang-21 lld-21 llvm-21)"
	tell has_toolchain theos-toolchain "$THEOS/toolchain/linux/iphone (ld64 for arm64e)"
	tell has_sdk ios-sdk "$THEOS/sdks/iPhoneOS16.5.sdk"
	tell has_ldid ldid "$THEOS/toolchain/linux/iphone/bin/ldid"
	p=$(missing_packages)
	if [ -z "$p" ]; then echo "ok packages"; else echo "missing packages (apt:$p)"; bad=1; fi
	tell has_7z 7zip "apt: 7zip"
	tell has_lldlink lld-link "apt: lld"
	tell has_rust "rust $RUST with aarch64-apple-ios" "rustup toolchain install $RUST --target aarch64-apple-ios"
	tell has_nightly "rust $NIGHTLY with rust-src" "rustup toolchain install $NIGHTLY --component rust-src"
	tell has_ipsw ipsw "3.1.746 or newer"
	tell has_python fairlady-python "$ROOT/.venv (tools/ios-hyper/fairlady/requirements.txt)"
	tell has_edk mu-python "$ROOT/.tools/edk"
	tell has_rcodesign rcodesign "apple-codesign $RCODESIGN_VERSION (signs the Control Center bundle)"
	return $bad
}

fetch() { # fetch URL SHA256 FILE
	curl -fL --retry 5 --progress-bar -o "$3.part" "$1" || die "could not download $1"
	echo "$2  $3.part" | sha256sum -c --quiet || { rm -f "$3.part"; die "$1 is not the expected file (checksum)"; }
	mv "$3.part" "$3"
}

install_all() {
	[ "$(id -u)" != 0 ] || die "run as your normal Ubuntu user, not as root (theos refuses root)"
	has_ubuntu || die "this installer supports Ubuntu 26.04 or newer (use the manual package list for another distribution)"
	local arch libc arch_name
	case "$(uname -m)" in
		x86_64) arch=x86_64; libc=unknown-linux-musl; arch_name=linux_x86_64;;
		aarch64|arm64) arch=aarch64; libc=unknown-linux-musl; arch_name=linux_arm64;;
		*) die "unsupported machine $(uname -m) (x86_64 and aarch64 are supported)";;
	esac
	local p f
	p=$(missing_packages)
	if [ -n "$p" ]; then
		echo "prepare-linux: Ubuntu packages (your Ubuntu password may be asked):$p"
		sudo apt-get update && sudo apt-get install -y $p || die "apt could not install the packages"
	fi
	mkdir -p "$BIN"
	t=$(mktemp -d); PREP_TMP=$t
	if [ ! -d "$THEOS/.git" ] && ! has_toolchain; then
		echo "prepare-linux: theos"
		[ ! -e "$THEOS" ] || die "$THEOS exists but is not a complete theos: move it away and start again"
		git clone -q --depth 1 --recursive --shallow-submodules https://github.com/theos/theos.git "$THEOS" ||
			die "could not fetch theos"
	fi
	if ! has_toolchain; then
		echo "prepare-linux: theos' $arch toolchain"
		curl -fL --retry 5 --progress-bar -o "$t/toolchain.tar.xz" \
			"https://github.com/L1ghtmann/llvm-project/releases/latest/download/iOSToolchain-$arch.tar.xz" ||
			die "could not download theos' toolchain"
		mkdir -p "$THEOS/toolchain"
		tar -xJf "$t/toolchain.tar.xz" -C "$THEOS/toolchain" || die "could not unpack theos' toolchain"
		has_toolchain || die "theos' toolchain has no linux/iphone/bin/ld"
	fi
	if ! has_sdk; then
		echo "prepare-linux: the iPhoneOS 16.5 SDK"
		git clone -q --depth 1 --filter=blob:none --sparse https://github.com/theos/sdks.git "$t/sdks" &&
			git -C "$t/sdks" sparse-checkout set iPhoneOS16.5.sdk || die "could not fetch the SDK"
		mkdir -p "$THEOS/sdks"
		rm -rf "$THEOS/sdks/iPhoneOS16.5.sdk"
		mv "$t/sdks/iPhoneOS16.5.sdk" "$THEOS/sdks/" || die "the SDK is not in theos/sdks"
	fi
	if ! command -v rustup > /dev/null; then
		echo "prepare-linux: Rust $RUST and $NIGHTLY"
		curl -fsSL --retry 5 -o "$t/rustup.sh" https://sh.rustup.rs || die "could not download rustup"
		sh "$t/rustup.sh" -y -q --profile minimal --default-toolchain "$RUST" || die "rustup did not install"
	fi
	if ! has_rust; then
		rustup toolchain install "$RUST" --profile minimal --target aarch64-apple-ios ||
			die "could not install Rust $RUST"
	fi
	if ! has_nightly; then
		rustup toolchain install "$NIGHTLY" --profile minimal --component rust-src ||
			die "could not install Rust $NIGHTLY"
	fi
	if ! has_ipsw; then
		local ipsw_sha
		if [ "$arch" = x86_64 ]; then ipsw_sha=b8015fbe29fac61b74a483c029ad3cd739017436f5dea30413d8d2575e8d0f84
		else ipsw_sha=1f491f0a0393da9c76f0605b89752538e46682db7c77f025e370b97237fda351; fi
		echo "prepare-linux: ipsw $IPSW_VERSION"
		fetch "https://github.com/blacktop/ipsw/releases/download/v$IPSW_VERSION/ipsw_${IPSW_VERSION}_$arch_name.tar.gz" \
			"$ipsw_sha" "$t/ipsw.tar.gz"
		tar -xzf "$t/ipsw.tar.gz" -C "$t" ipsw && install -m 755 "$t/ipsw" "$BIN/ipsw" ||
			die "could not unpack ipsw"
	fi
	if ! has_rcodesign; then
		local rc_sha
		if [ "$arch" = x86_64 ]; then rc_sha=dbe85cedd8ee4217b64e9a0e4c2aef92ab8bcaaa41f20bde99781ff02e600002
		else rc_sha=4af92c87ddf52f5f2d1258a3b4e56c7dcb8f1b2468df744976c5f139e031961f; fi
		echo "prepare-linux: rcodesign $RCODESIGN_VERSION"
		fetch "https://github.com/indygreg/apple-platform-rs/releases/download/apple-codesign/$RCODESIGN_VERSION/apple-codesign-$RCODESIGN_VERSION-$arch-$libc.tar.gz" \
			"$rc_sha" "$t/rcodesign.tar.gz"
		tar -xzf "$t/rcodesign.tar.gz" -C "$t"
		f=$(find "$t" -type f -name rcodesign | head -1)
		[ -n "$f" ] || die "could not find rcodesign in its archive"
		install -m 755 "$f" "$BIN/rcodesign"
	fi
	if ! has_python; then
		echo "prepare-linux: fairlady's Python environment"
		[ -x "$ROOT/.venv/bin/python3" ] || python3 -m venv "$ROOT/.venv" || die "python3 -m venv failed"
		"$ROOT/.venv/bin/python3" -m pip install -r "$HERE/requirements.txt" ||
			die "pip could not install fairlady's Python requirements"
	fi
	if ! has_edk; then
		echo "prepare-linux: Mu's Python environment"
		[ -x "$ROOT/.tools/edk/bin/python3" ] || python3 -m venv "$ROOT/.tools/edk" || die "python3 -m venv failed"
		"$ROOT/.tools/edk/bin/python3" -m pip install \
			edk2-pytool-extensions==0.31.8 edk2-pytool-library==0.23.18 ||
			die "pip could not install Mu's Python requirements"
	fi
	echo
	check || die "something is still missing (above)"
	if ! command -v adb > /dev/null; then
		echo "prepare-linux: adb/fastboot are not installed (needed only to read or write the phone)"
		echo "  sudo apt-get install android-tools-adb android-tools-fastboot"
		echo "  On Windows, usbipd-win can attach the phone to WSL; alternatively use Windows' adb.exe from WSL."
	fi
}

if [ "$MODE" = --check ]; then check; else install_all; fi

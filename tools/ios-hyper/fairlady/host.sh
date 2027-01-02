# shellcheck shell=bash
# Host-side Darwin tools for the PLZ110 build. Source this file; do not run it.
#
# macOS uses Xcode. Linux and Windows' WSL 2 use theos' cctools (for an
# arm64e-capable ld64) and LLVM for the compiler and binary utilities.
# Nothing here writes to the host. Callers check the tools they need.
#
# Inputs (all optional, inherited from the environment):
#   THEOS        theos with toolchain/linux/iphone and sdks/iPhoneOS16.5.sdk
#   LLVM         directory of clang, llvm-lipo, llvm-nm, ... (Linux)
#   DARWIN_LD    ld64 (theos' cctools on Linux, Xcode's on macOS)
#   RCODESIGN    rcodesign (Linux; only its bundle signing is needed)
#   LDID         ldid
#
# Outputs: FL_HOST_OS, FL_DARWIN_* tool paths, and the same values in the
# variables the shared scripts already read (THEOS, DARWIN_SDK, DARWIN_LD,
# LDID). DARWIN_SDK is deliberately not set here on macOS: the userland
# still builds against theos' iPhoneOS16.5.sdk, while FL_DARWIN_SDK is
# whichever SDK the host's compiler utilities use. FL_DARWIN_CODESIGN_KIND
# is "native" for Xcode's codesign and "rcodesign" for the cross-platform
# signer.

FL_HOST_OS=${FL_HOST_OS:-$(uname -s)}
FL_FAIRLADY=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
FL_REPO=$(cd "$FL_FAIRLADY/../../.." && pwd)

THEOS=${THEOS:-$FL_REPO/.tools/theos}
export THEOS

# fl_sha256: the SHA-256 of standard input, without a filename
fl_sha256() {
	if command -v sha256sum > /dev/null 2>&1; then
		sha256sum | awk '{print $1}'
	elif command -v shasum > /dev/null 2>&1; then
		shasum -a 256 | awk '{print $1}'
	else
		python3 -c 'import hashlib, sys; print(hashlib.sha256(sys.stdin.buffer.read()).hexdigest())'
	fi
}

if [ "$FL_HOST_OS" = Darwin ]; then
	FL_DARWIN_SDK=${DARWIN_SDK:-$(xcrun --sdk iphoneos --show-sdk-path 2>/dev/null || true)}
	FL_DARWIN_CC=${FL_DARWIN_CC:-$(xcrun --sdk iphoneos --find clang 2>/dev/null || true)}
	FL_DARWIN_CXX=${FL_DARWIN_CXX:-$(xcrun --sdk iphoneos --find clang++ 2>/dev/null || true)}
	FL_DARWIN_AR=${FL_DARWIN_AR:-$(xcrun --sdk iphoneos --find ar 2>/dev/null || true)}
	FL_DARWIN_RANLIB=${FL_DARWIN_RANLIB:-$(xcrun --sdk iphoneos --find ranlib 2>/dev/null || true)}
	FL_DARWIN_NM=${FL_DARWIN_NM:-$(xcrun --sdk iphoneos --find nm 2>/dev/null || true)}
	FL_DARWIN_STRIP=${FL_DARWIN_STRIP:-$(xcrun --sdk iphoneos --find strip 2>/dev/null || true)}
	FL_DARWIN_LIPO=${FL_DARWIN_LIPO:-$(xcrun --sdk iphoneos --find lipo 2>/dev/null || true)}
	FL_DARWIN_INSTALL_NAME_TOOL=${FL_DARWIN_INSTALL_NAME_TOOL:-$(xcrun --sdk iphoneos --find install_name_tool 2>/dev/null || true)}
	FL_DARWIN_OTOOL=${FL_DARWIN_OTOOL:-$(xcrun --sdk iphoneos --find otool 2>/dev/null || true)}
	DARWIN_LD=${DARWIN_LD:-$(xcrun --sdk iphoneos --find ld 2>/dev/null || true)}
	LDID=${LDID:-$(command -v ldid 2>/dev/null || true)}
	FL_DARWIN_CODESIGN=${FL_DARWIN_CODESIGN:-$(xcrun --sdk iphoneos --find codesign 2>/dev/null || /usr/bin/codesign)}
	FL_DARWIN_CODESIGN_KIND=native
	FL_7Z=${FL_7Z:-$(command -v 7zz 2>/dev/null || command -v 7z 2>/dev/null || true)}
elif [ "$FL_HOST_OS" = Linux ]; then
	# The upstream Linux build uses LLVM 21. Keep LLVM=DIR as an override, and
	# accept another installed LLVM when its whole Mach-O tool set is present.
	if [ -z "${LLVM:-}" ]; then
		for d in /usr/lib/llvm-21/bin /usr/lib/llvm-20/bin /usr/lib/llvm-19/bin; do
			if [ -x "$d/clang" ] && [ -x "$d/llvm-lipo" ] && [ -x "$d/llvm-nm" ] &&
				[ -x "$d/llvm-ar" ] && [ -x "$d/llvm-ranlib" ] && [ -x "$d/llvm-strip" ]; then
				LLVM=$d
				break
			fi
		done
		if [ -z "${LLVM:-}" ]; then
			clang_dir=
			if command -v clang > /dev/null 2>&1; then
				clang_dir=$(dirname "$(command -v clang)")
			fi
			if [ -n "$clang_dir" ] && [ -x "$clang_dir/llvm-lipo" ] && [ -x "$clang_dir/llvm-nm" ]; then
				LLVM=$clang_dir
			fi
		fi
	fi
	export LLVM
	if [ -n "${LLVM:-}" ] && [ -z "${XNU_CLANG_DIR:-}" ]; then
		XNU_CLANG_DIR=$LLVM
		export XNU_CLANG_DIR
	fi
	CCTOOLS=$THEOS/toolchain/linux/iphone/bin
	FL_DARWIN_SDK=${DARWIN_SDK:-$THEOS/sdks/iPhoneOS16.5.sdk}
	FL_DARWIN_CC=${FL_DARWIN_CC:-${LLVM:+$LLVM/clang}}
	FL_DARWIN_CXX=${FL_DARWIN_CXX:-${LLVM:+$LLVM/clang++}}
	FL_DARWIN_AR=${FL_DARWIN_AR:-${LLVM:+$LLVM/llvm-ar}}
	FL_DARWIN_RANLIB=${FL_DARWIN_RANLIB:-${LLVM:+$LLVM/llvm-ranlib}}
	FL_DARWIN_NM=${FL_DARWIN_NM:-${LLVM:+$LLVM/llvm-nm}}
	FL_DARWIN_STRIP=${FL_DARWIN_STRIP:-${LLVM:+$LLVM/llvm-strip}}
	FL_DARWIN_LIPO=${FL_DARWIN_LIPO:-${LLVM:+$LLVM/llvm-lipo}}
	FL_DARWIN_INSTALL_NAME_TOOL=${FL_DARWIN_INSTALL_NAME_TOOL:-${LLVM:+$LLVM/llvm-install-name-tool}}
	FL_DARWIN_OTOOL=${FL_DARWIN_OTOOL:-${LLVM:+$LLVM/llvm-otool}}
	DARWIN_LD=${DARWIN_LD:-$CCTOOLS/ld}
	LDID=${LDID:-$(command -v ldid 2>/dev/null || true)}
	if [ -z "$LDID" ] && [ -x "$CCTOOLS/ldid" ]; then
		LDID=$CCTOOLS/ldid
	fi
	FL_DARWIN_CODESIGN=${RCODESIGN:-$(command -v rcodesign 2>/dev/null || true)}
	FL_DARWIN_CODESIGN_KIND=rcodesign
	FL_7Z=${FL_7Z:-$(command -v 7z 2>/dev/null || command -v 7zz 2>/dev/null || true)}
else
	echo "fairlady host: unsupported host $FL_HOST_OS (use macOS, Linux or Windows' WSL 2)" >&2
	FL_DARWIN_SDK=
	FL_DARWIN_CODESIGN_KIND=
	FL_7Z=
fi

export FL_HOST_OS FL_FAIRLADY FL_REPO
export DARWIN_LD LDID
export FL_DARWIN_SDK FL_DARWIN_CC FL_DARWIN_CXX FL_DARWIN_AR FL_DARWIN_RANLIB
export FL_DARWIN_NM FL_DARWIN_STRIP FL_DARWIN_LIPO FL_DARWIN_INSTALL_NAME_TOOL
export FL_DARWIN_OTOOL FL_DARWIN_CODESIGN FL_DARWIN_CODESIGN_KIND FL_7Z

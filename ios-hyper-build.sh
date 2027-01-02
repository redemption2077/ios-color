#!/bin/bash
# ios-hyper-build.sh: Xiaomi 17 Pro Max (popsicle), 17 Pro (pandora) and OnePlus 15T (fairlady).
#
#   IPSW=FILE         Apple's iOS 27.0 (24A437) for the iPhone 11, iPhone12,1_27.0_24A437_Restore.ipsw
#   PHONE_PULL=DIR    what tools/ios-hyper/phone/pull-phone.sh copied off your phone (HyperOS or ColorOS)
#   (and an internet connection: the outside projects are fetched at pinned versions, external/README.md)
#
# Put them in ios-hyper.conf beside this script (KEY=VALUE lines; never published) or in the environment. Optional:
#   WORK=DIR          where everything goes (default: build/ios-hyper here)
#   THEOS=DIR         theos, with sdks/iPhoneOS16.5.sdk (default ~/theos)
#   IPSW16=FILE       an iOS 16.5 (20F66) iPhone X IPSW already on disk (else Face ID's 4 models come from Apple's server)
#   BOOT_ARGS_EXTRA   more boot arguments (the line is limited to ~500 characters)
#   LANGUAGES         iOS's languages (default "en zh": English and Chinese, with the Chinese keyboards); codes such as
#                     "en zh ja ko", or "all" for every language (about 3 GB more)
#   STEP=NAME         run from that step on (steps below); ONLY=NAME: that step alone
#   BOARD=NAME        popsicle, pandora or fairlady (OnePlus 15T); default: the phone PHONE_PULL is from
#
# What comes out, in $WORK/out:
#   system27.apfs     the iOS system image  -> tools/ios-hyper/phone/install-system.sh (first install, into a DSU)
#   boot-avb.img      OnePlus 15T C.25 boot menu + iOS; goes in the slot ColorOS does not run from
#   boot_b-avb.img    the boot menu + iOS   -> tools/ios-hyper/phone/ios-hyper-setup.sh (boot_b, or boot_a when HyperOS
#                     runs from slot b: the same image), Documentation guide
#   test-boot.img     Xiaomi only, for its fastboot trial path
# Nothing here writes to the phone. Everything made from your phone and from Apple's files stays in $WORK.
set -euo pipefail
REPO=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
[ -f "$REPO/ios-hyper.conf" ] && { set -a; . "$REPO/ios-hyper.conf"; set +a; }
# (the phone the files are from, as pull-phone.sh wrote it down; an older copy has no such note and is a popsicle's)
[ -n "${BOARD:-}" ] || BOARD=$(cat "${PHONE_PULL:-/nonexistent}/device" 2>/dev/null | tr -d '\r\n ' || true)
BOARD=${BOARD:-popsicle}
# what differs between the phones the build knows (arch/arm64/boot/dts/BOARD/board.dts has the rest):
#   ISLAND  the iPhone Darwin is told it is (arch/arm64/boot/src/run.c island=): 2868 the 18 Pro Max (1320 x 2868),
#           2622 the 18 Pro (1206 x 2622). pandora (1220 x 2656, 2.177) has the shape of both (2.173, 2.174); it ran with
#           2868 on the mofasama branch, touch working, while its one try of 2622 lost touch (not explained since):
#           2868 until ISLAND=2622 is seen working on a 17 Pro
#   CAM     the loader's camera bring-up (cam=): popsicle's four sensors (drivers/board/camera_sm8850.c); 0 on a phone
#           whose cameras it does not know
case "$BOARD" in
popsicle) ISLAND=${ISLAND:-2868}; CAM=${CAM:-5} ;;
pandora)  ISLAND=${ISLAND:-2868}; CAM=${CAM:-0} ;;
fairlady) ISLAND=${ISLAND:-2868}; CAM=0; WORK=${WORK:-$REPO/build/ios-hyper/fairlady}
	case "$WORK" in /*) ;; *) WORK=$PWD/$WORK ;; esac ;;
*) echo "ios-hyper-build: BOARD=$BOARD: popsicle, pandora or fairlady" >&2; exit 1 ;;
esac
export BOARD
WORK=${WORK:-$REPO/build/ios-hyper}
export IOS=${IOS:-$WORK/ios27}
export OBJ=${OBJ:-$IOS/obj}
PHONE=$WORK/phone
B=$WORK/boot
OUT=$WORK/out
STEPS="check fetch-uefi phone identity unpack wifi kernel dyld ffmpeg libraries external small jb system uefi loader boot"
die() { echo "ios-hyper-build: $*" >&2; exit 1; }
say() { echo; echo "=== ios-hyper-build: $*"; }
if [ "$BOARD" = fairlady ]; then
	(umask 077 && mkdir -p "$WORK")
	# Keep the workspace private. APFS copies the staging tree's Unix
	# modes verbatim, including directory traversal for mobile (uid 501).
	umask 022
	# shellcheck source=tools/ios-hyper/fairlady/build.sh
	source "$REPO/tools/ios-hyper/fairlady/build.sh"
else
	export THEOS=${THEOS:-$HOME/theos}
fi
mkdir -p "$WORK" "$B" "$OUT"
if [ -f "$WORK/.board" ]; then
	[ "$(cat "$WORK/.board")" = "$BOARD" ] || die "WORK belongs to another board"
elif [ -e "$PHONE/.done" ] && [ "$BOARD" = fairlady ]; then
	die "unidentified cached phone in WORK"
fi
printf '%s\n' "$BOARD" > "$WORK/.board"
case " $STEPS " in *" ${ONLY:-check} "*) ;; *) die "unknown step $ONLY ($STEPS)" ;; esac
LOG=$WORK/build.log

# the outside projects' build folders and the kernel's tree: kernel/env.sh's places (beside the repository)
XNUDEPS=$(bash -c "source '$REPO/kernel/env.sh' > /dev/null 2>&1; echo \"\$XNUDEPS\"")
XNU_SRC=$(bash -c "source '$REPO/kernel/env.sh' > /dev/null 2>&1; echo \"\$XNU_SRC\"")
export EXT=${EXT:-$XNUDEPS/external}
export MU=${MU:-$EXT/Mu-Silicium}

run_step() {
	local step=$1
	if [ -n "${ONLY:-}" ]; then [ "$ONLY" = "$step" ] || return 0
	elif [ -n "${STEP:-}" ]; then
		case " $STEPS " in *" $STEP "*) ;; *) die "STEP=$STEP: no such step ($STEPS)";; esac
		[ "${started:-}" = 1 ] || [ "$STEP" = "$step" ] || return 0
		started=1
	fi
	say "$step"
	"step_$step"
}

step_check() {
	[ "$BOARD" != fairlady ] || { fairlady_check; return; }
	local missing=
	export PATH=$HOME/.cargo/bin:$PATH
	for t in git curl python3 make clang lld ld.lld zstd xz 7z unzip cmake ninja bison flex go cargo rustup \
		aarch64-linux-gnu-objcopy ipsw rsync; do
		command -v "$t" > /dev/null || missing="$missing $t"
	done
	[ -z "$missing" ] || die "missing tools:$missing (Documentation/ios-hyper-guide.md lists how to install them)"
	[ -d "$THEOS/sdks/iPhoneOS16.5.sdk" ] || die "no $THEOS/sdks/iPhoneOS16.5.sdk (theos + https://github.com/theos/sdks)"
	[ -x "$THEOS/toolchain/linux/iphone/bin/ld" ] || die "no theos toolchain in $THEOS/toolchain/linux/iphone (theos' installer)"
	[ -n "${IPSW:-}" ] && [ -f "$IPSW" ] || [ -f "$IOS/BuildManifest.plist" ] || die "IPSW=FILE: Apple's iOS 27.0 (24A437) iPhone12,1 IPSW"
	[ -n "${PHONE_PULL:-}" ] && [ -d "$PHONE_PULL/partitions" ] || [ -f "$PHONE/.done" ] ||
		die "PHONE_PULL=DIR: tools/ios-hyper/phone/pull-phone.sh DIR, with your phone in HyperOS"
	echo "tools, theos, inputs: fine"
}

step_fetch-uefi() {
	bash "$REPO/uefi/build.sh" --fetch
}

step_phone() {
	if [ "$BOARD" = fairlady ]; then
		[ "$(cat "$PHONE_PULL/device")" = fairlady ] || die "wrong PHONE_PULL"
		"$FL_PY" "$REPO/tools/ios-hyper/fairlady/sources.py" dtc
		make -s -C "$REPO/upstream/dtc" NO_PYTHON=1 NO_YAML=1 'CFLAGS=-O2 -Wall -DNO_YAML' libfdt
		rm -rf "$PHONE.new"
		python3 -I "$REPO/tools/ios-hyper/phone/arrange-phone-files.py" "$PHONE_PULL" "$PHONE.new"
		touch "$PHONE.new/.done"
		rm -rf "$PHONE"
		mv "$PHONE.new" "$PHONE"
		return
	fi
	# The cached files predate boot-vbmeta.bin's slot-neutral name: Xiaomi
	# users may only have the old boot_a-vbmeta.bin. Reuse that verified
	# output instead of re-extracting or failing in step_boot. New caches
	# get boot-vbmeta.bin from arrange-phone-files.py.
	if [ -f "$PHONE/.done" ] && [ -s "$PHONE/boot-vbmeta.bin" ]; then
		echo "already arranged ($PHONE)"
		return
	fi
	if [ -f "$PHONE/.done" ] && [ -s "$PHONE/boot_a-vbmeta.bin" ]; then
		cp "$PHONE/boot_a-vbmeta.bin" "$PHONE/boot-vbmeta.bin"
		echo "migrated the older cache: boot_a-vbmeta.bin -> boot-vbmeta.bin"
		return
	fi
	[ -d "${PHONE_PULL:-}/partitions" ] ||
		die "the cached phone files in $PHONE have no boot-vbmeta.bin; run pull-phone.sh into a new directory and set PHONE_PULL to rebuild them"
	rm -rf "$PHONE"
	BINARIES=$MU/Binaries python3 -I "$REPO/tools/ios-hyper/phone/arrange-phone-files.py" "$PHONE_PULL" "$PHONE"
	touch "$PHONE/.done"
}

step_identity() {
	SEED=$(python3 "$REPO/tools/identity.py" "$BOARD" | sed -n 's/^identity=//p' | head -1)
	[ -n "$SEED" ] || die "tools/identity.py gave no seed"
	echo "this phone's identity seed is kept in ${XDG_CONFIG_HOME:-$HOME/.config}/hakios/identity/$BOARD (your phone's own: never share it)"
}

step_unpack() {
	if [ "$BOARD" = fairlady ]; then "$FL_PY" "$FL" unpack "$WORK" "$IPSW"; fi
	if [ ! -f "$IOS/BuildManifest.plist" ]; then
		bash "$REPO/darwin/tools/unpack.sh" "$IPSW" "$IOS"
	fi
	python3 -c "import plistlib, sys
m = plistlib.load(open(sys.argv[1], 'rb'))
assert m.get('ProductBuildVersion') == '24A437' and 'iPhone12,1' in m.get('SupportedProductTypes', []), \
    'not iOS 27.0 (24A437) for the iPhone 11: ' + str(m.get('ProductBuildVersion'))" "$IOS/BuildManifest.plist" ||
		die "$IOS holds another IPSW: this port is made for iOS 27.0 (24A437), iPhone12,1"
	echo "iOS 27.0 (24A437) unpacked in $IOS"
}

# the Wi-Fi radio's runtime (Linux's ath12k on UniXNU's Ath12kWifi): an object the kernel links (kernel/build.sh PEACH_OBJECT)
step_wifi() {
	if [ "$BOARD" = fairlady ]; then
		# nw_pk selects the built-in UniXNU Peach backend, as on popsicle.
		if [ -s "$PHONE/fw/wlan_mac.bin" ]; then
			echo "fairlady: native Peach on PCIe 0, ColorOS board data"
		else
			echo "fairlady: no permanent Wi-Fi address in this pull, leaving the radio off"
		fi
		return
	fi
	THEOS=$THEOS bash "$REPO/external/ath12k/build.sh"
}

# FFmpeg's video decoders, for the video library inj26.sh makes
step_ffmpeg() { bash "$REPO/external/ffmpeg/build.sh"; }

step_kernel() {
	[ "$BOARD" != fairlady ] || { fairlady_kernel; return; }
	# this phone's audio graphs (out of its calibration database) and firmware: into the tree, never published
	cp "$PHONE"/audio/sm8850_adsp_*.h "$REPO/drivers/board/"
	rm -rf "$REPO/firmware/$BOARD/fw"; mkdir -p "$REPO/firmware/$BOARD"
	cp -R "$PHONE/fw" "$REPO/firmware/$BOARD/fw"
	# pandora's rear touch (a FocalTech the host loads, board/goodix.c): its firmware from this phone, into the tree only;
	# without it the kernel has the empty stand-in and the rear touch says "no firmware built in"
	local fts="${PHONE_PULL:-}/odm/firmware/focaltech_ts_fw.bin"
	if [ "$BOARD" = pandora ] && [ -f "$fts" ] && [ -d "$XNU_SRC/bsd/dev/board" ]; then
		python3 -I "$REPO/tools/mk-focaltech-fw.py" "$fts" "$XNU_SRC/bsd/dev/board/focaltech_fw.h"
		echo "kernel: rear touch firmware from $fts"
	fi
	[ -f "$EXT/ath12k/out/ath12k.o" ] || die "no Wi-Fi runtime ($EXT/ath12k/out/ath12k.o): STEP=wifi"
	# (the telephoto lens chip's firmware; phone files arranged by an older version have none: that lens then does not focus)
	local tele=$PHONE/tele-ois
	[ -d "$tele" ] || tele=
	TELE_OIS_FW=$tele DARWIN_SDK=$THEOS/sdks/iPhoneOS16.5.sdk PEACH_OBJECT=$EXT/ath12k/out/ath12k.o PATH=$HOME/.cargo/bin:$PATH \
		bash "$REPO/kernel/build.sh"
	cp -L "$XNU_SRC/BUILD/obj/mach.development.bcm2837" "$B/kernel"
	echo "kernel: $B/kernel"
}

step_dyld() {
	if [ "${NATIVE_ARM64E:-0}" = 1 ]; then
		[ -s "$IOS/dyld/dyld_shared_cache_arm64e" ] || die "missing original arm64e cache"
		echo "using the original arm64e dyld cache"; return
	fi
	[ -d "$IOS/dyld-strip" ] && { echo "already made ($IOS/dyld-strip)"; return; }
	# (pacstrip: darwin/userland/env.sh makes it when it is missing)
	bash -c "source '$REPO/darwin/userland/env.sh' > /dev/null" || die "darwin/userland/env.sh failed (pacstrip needs libcrypto: sudo apt install libssl-dev)"
	rm -rf "$IOS/dyld-strip.new"; mkdir -p "$IOS/dyld-strip.new"
	"$REPO/arch/arm64/tools/pacstrip" cache "$IOS/dyld-strip.new" "$IOS"/dyld/dyld_shared_cache_arm64e "$IOS"/dyld/dyld_shared_cache_arm64e.[0-9]* > /dev/null
	# (iOS 27.0 24A437's corecrypto FIPS value pair, "In variable" / "MAC generated": with it, the stripped cache is byte
	# for byte the one the developer's phone runs)
	python3 -I "$REPO/darwin/tools/fips26.py" "$IOS/dyld-strip.new" \
		95D6FCE4016D67584F802F33BDA7BA15A15FBDF92A0BAB2E94C36DF5EA664136 \
		9D12D07C22A54CA68163D38D95393F8F7F3D98A23360B5FF77433E49FF276BC2
	mv "$IOS/dyld-strip.new" "$IOS/dyld-strip"
}

step_libraries() {
	# inj26.sh links these two, so they come first: openh264 (screen recording), and redwood (Siri's answers, and the
	# Apple Account sign-in of the small image)
	[ -f "$EXT/openh264/prefix/lib/libopenh264.a" ] || bash "$REPO/external/openh264/build.sh"
	[ "$BOARD" = fairlady ] || [ -f "$OBJ/redwood_anisetted" ] || bash "$REPO/external/redwood/build.sh"
	bash "$REPO/darwin/userland/inj26.sh"
}

step_external() {
	[ "$BOARD" != fairlady ] || { fairlady_external; return; }
	for r in external/turnip/build.sh external/metal2vulkan/build.sh darwin/userland/metal27.sh external/osmesa/build.sh \
		darwin/userland/opengl27.sh external/procursus/build.sh external/ipatool/build.sh external/unfairplay/build.sh \
		external/sapd/build.sh external/faceid/build.sh; do
		echo "--- $r"
		bash "$REPO/$r"
	done
	if [ "${NATIVEMETAL:-0}" = 1 ]; then
		echo "--- external/nativemetal/build.sh"
		bash "$REPO/external/nativemetal/build.sh"
	else
		rm -f "$OBJ/libNativeAdrenoMetalV2.dylib"
	fi
}

step_small() {
	local voice=$PHONE/audio/voice-cal.bin sensors=$PHONE/sensors.pack
	if [ "$BOARD" = fairlady ]; then voice=; sensors=; fi
	BOARD=$BOARD SHARE=${SHARE-1} SENSORS_PACK=$sensors VOICE_CAL=$voice \
		bash "$REPO/darwin/userland/root26-darwin.sh"
	cp "$IOS/root26-darwin.apfs" "$B/root.apfs"
	cp "$IOS/flashboot.apfs" "$B/flashboot.apfs"
}

step_jb() {
	[ -d "$REPO/components/tweaks/jb/root/var/jb" ] && { echo "already made (components/tweaks/jb)"; return; }
	bash "$REPO/components/tweaks/tools/mk-jb.sh"
}

step_system() {
	# (WORK=: mkimage26.py's own tree, which it deletes first -- never this script's WORK, which ios-hyper.conf may export)
	WORK=$IOS/image-tree LAUNCHDAEMONS=$IOS/jobs26 METAL=1 MODEM_FW=$PHONE/fw-system BOARD=$BOARD FACEID_V165=${FACEID_V165:-$EXT/faceid/Vision.framework} \
		SYSTEM_EXTRA=$OBJ/system-extra python3 "$REPO/darwin/tools/mkimage26.py" --prune --metal "$OUT/system27.apfs"
}

step_uefi() {
	bash "$REPO/uefi/build.sh" "$PHONE" "$B/SILICIUM_UEFI.fd"
}

step_loader() {
	local menu=0f100000:101:0 flags=-DPAYLOAD_BASE=0xE0600000ULL autoboot=boot_b,boot_a pe_base=0xE8000000
	if [ "$BOARD" = fairlady ]; then
		# C.25 ButtonsDxe supplies both arrow keys. No Xiaomi TLMM 101.
		menu=0:0:30
		# C.25 only, but either ColorOS slot may be active: the menu may be
		# in boot_a or boot_b. The loader finds the one that holds it.
		autoboot=boot_a,boot_b
		flags=-DFAIRLADY_C25=1
		pe_base=0xB8000000  # inside the C.25 DXE heap, below the XBL kernel reservation
		mkdir -p "$REPO/build/boards"
		# The menu art is checked in: no Swift/AppKit host is needed. Its
		# generator is tools/ios-hyper/fairlady/coloros.swift on macOS.
		cp "$REPO/tools/ios-hyper/fairlady/coloros.h" "$REPO/build/boards/coloros.h"
		# The macOS UEFI build carries a zig-provided lld-link; the shared
		# Linux UEFI build uses the host's lld-link.
		if [ "$FL_HOST_OS" = Darwin ]; then
			export LOADER_LINK="$MU/host-bin/lld-link"
		fi
		export IDENTITY="$REPO/private/24A437/DeviceTree.n104ap.im4p"
		[ -s "$IDENTITY" ] || die "missing 24A437 device tree"
	fi
	(cd "$REPO/arch/arm64/boot" && LOADER_CFLAGS="$flags" LOADER_BASE="$pe_base" bash ./build.sh)
	python3 "$REPO/arch/arm64/boot/mkpayload.py" -o "$B/payload.bin" loader.efi="$REPO/arch/arm64/boot/loader.efi" \
		--menu "$menu" --autoboot "$autoboot" --usb
}

step_boot() {
	[ -n "${SEED:-}" ] || step_identity > /dev/null
	# all 8 cores: the kernel has core 0 too and the storage to itself (c8=12; the loader reads ufs_native=1). Nothing resets
	# a hang then (hold Power for 15 s), and there is no live log over USB: CORES=7 leaves core 0 to the loader, for that
	local cores="bootcpu=1 cpus=7" storage=""
	# (the Xiaomi 17 Pro: 7, what pandora-ios runs it with; a hang there restarts the phone by itself)
	case "${CORES:-$([ "$BOARD" = pandora ] && echo 7 || echo 8)}" in
	7) ;;
	8) cores="cpus=8" storage=" ufs_native=1 c8=12 ufs_ah8=5000" ;;
	*) die "CORES=${CORES}: 7 or 8" ;;
	esac
	local power_arg=""
	if [ "${ENABLE_POWERLOG:-1}" = "1" ] && [[ " ${BOOT_ARGS_EXTRA:-} " != *" exec_deny="* ]]; then
		power_arg=" exec_deny="
	fi
	local torch=3 options="spk_gain=20 m2v_appdump=0 modem_dsds=1 modem_dual_5g_sa=1" py=python3
	if [ "$BOARD" = fairlady ]; then
		py=$FL_PY
		"$py" "$FL" check-root "$WORK"
		options="root_apfs=ufs_darwin var_flash=ufs launchd_unsecure_cache=1"
		# Common display and GPU defaults are in pe_bootargs.c, as for Xiaomi.
		# torch=3 (the default above) gives Darwin the PMH0101's flashlight. USB is not blocked here: the generic
		# SM8850 usbmux driver accepts fairlady and starts at boot with usb_apple=1 (the userland shell helper
		# dies with a PAC exception in this image before its sysctl).
		options="$options thermal=1 fairlady_s3910=2 touchscreen=1 usb_apple=1 haptic=5"
		if [ -s "$PHONE/fw/wlan_mac.bin" ]; then
			options="$options nw=1 nw_pk=1"
		fi
		if [ -s "$PHONE/fw/brhbtnv20.bin" ] && [ "${FAIRLADY_BT:-1}" = 1 ]; then
			options="$options bt=2 bt_peri=1"
		fi
		if [ -f "$PHONE/gauge" ] && [ "$(cat "$PHONE/gauge")" = nfg8011b ]; then
			options="$options gauge=1"
		fi
	fi
	local line="loader_return_after=0 sb_delay=8 $cores torch=$torch cam=$CAM island=$ISLAND buttons=1 identity=$SEED"
	line="$line ufs=2 ufs_write=1$storage untethered=1 $options$power_arg ${BOOT_ARGS_EXTRA:-}"
	[ ${#line} -le 500 ] || die "the boot line is ${#line} characters: the loader refuses more than ~525"
	if [ "$BOARD" = fairlady ]; then
		"$py" "$REPO/tools/ios-hyper/mkbase.py" --board "$BOARD" --cc "$FL_DARWIN_CC" --mu "$MU" \
			--fd "$B/SILICIUM_UEFI.fd" --dtb "$PHONE/uefi/$BOARD.dtb" --payload "$B/payload.bin" -o "$B/base.img"
	else
		"$py" "$REPO/tools/ios-hyper/mkbase.py" --board "$BOARD" --mu "$MU" --fd "$B/SILICIUM_UEFI.fd" \
			--dtb "$PHONE/uefi/$BOARD.dtb" --payload "$B/payload.bin" -o "$B/base.img"
	fi
	python3 "$REPO/tools/ios-hyper/mkrecovery.py" --base "$B/base.img" --fd "$B/SILICIUM_UEFI.fd" --max 100663296 \
		--loader-payload "$B/payload.bin" --kernel "$B/kernel" --root "$B/root.apfs" --resident "$B/flashboot.apfs" \
		--cmdline "$line" --label "ios-hyper $BOARD $(date +%Y-%m-%d)" -o "$B/boot_b.img"
	python3 "$REPO/tools/ios-hyper/checkrecovery.py" "$B/boot_b.img" | tail -2
	local target=boot_b-avb.img
	[ "$BOARD" != fairlady ] || target=boot-avb.img
	python3 "$REPO/tools/ios-hyper/mkavbfooter.py" "$B/boot_b.img" --stock-vbmeta "$PHONE/boot-vbmeta.bin" -o "$OUT/$target"
	if [ "$BOARD" = fairlady ]; then
		(cd "$OUT" && sha256sum system27.apfs "$target" | tee SHA256SUMS)
		return
	fi
	python3 - "$OUT/boot_b-avb.img" "$OUT/test-boot.img" <<'PY'
import struct, sys
d = open(sys.argv[1], 'rb').read()
ks, rs = struct.unpack_from('<II', d, 8)
up = lambda n: (n + 4095) // 4096 * 4096
open(sys.argv[2], 'wb').write(d[:4096 + up(ks) + up(rs)])
PY
	(cd "$OUT" && sha256sum system27.apfs boot_b-avb.img test-boot.img 2>/dev/null | tee SHA256SUMS)
}

{
	echo "ios-hyper-build $(date '+%F %T'): BOARD=$BOARD WORK=$WORK"
	for s in $STEPS; do run_step "$s"; done
	say "done"
	if [ "$BOARD" = fairlady ]; then
		[ -n "${ONLY:-}" ] || echo "fairlady: see Documentation/fairlady.md before installation."
	else
		echo "Next (Documentation/ios-hyper-guide.md): try $OUT/test-boot.img from RAM, then install-system.sh + ios-hyper-setup.sh."
	fi
} 2>&1 | tee -a "$LOG"
exit "${PIPESTATUS[0]}"

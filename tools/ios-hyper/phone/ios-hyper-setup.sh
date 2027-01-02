#!/system/bin/sh
# OnePlus 15T PLZ110 C.25, ColorOS in slot A or B (Documentation/fairlady.md)
#   sh ios-hyper-setup.sh [--check] boot-avb.img SHA256
#   sh ios-hyper-setup.sh [--check] --restore
#   sh ios-hyper-setup.sh --check-boot       (no DSU or image yet: can the menu be installed?)
#   sh ios-hyper-setup.sh --check-switch     (only the persisted installer: may this menu start?)
# Only the inactive boot partition is written. Activation is separate. No firmware copy
# or automatic switch service on OnePlus. Restore leaves the DSU intact.
#
# Xiaomi only
# ios-hyper-setup.sh (2026-12-12) -- run as root on HyperOS: makes the phone's other slot the iOS boot menu.
# (12-19) The other slot is the one HyperOS does not run from: slot b on most phones, slot a on one whose HyperOS runs from
# slot b (GitHub issue 14). Below, "HyperOS's slot" and "the menu's slot"; the image is the same for both.
#
#   sh ios-hyper-setup.sh BOOT_B_IMAGE [SHA256]
#   sh ios-hyper-setup.sh --check BOOT_B_IMAGE [SHA256]     only step 1, the checks: changes nothing
#
# 1. checks: root, the image's checksum, HyperOS's own boot partition whole, the menu's slot's core firmware identical to HyperOS's
#    (xbl, tz, hyp, abl, uefi, aop, devcfg, ...: no anti-rollback question can come up)
# 2. backs up every partition of the menu's slot it writes, into /data/local/tmp/ios-hyper-backup/ (pull them to a computer)
# 3. copies from HyperOS's slot to the menu's what differs or is empty there and the bootloader needs:
#    imagefv modem modemfirmware dsp bluetooth pdp_cdb vendor_boot init_boot dtbo recovery vbmeta   (HyperOS's slot is only read)
# 4. writes BOOT_B_IMAGE into the menu's boot partition and reads it back
# 5. installs ios-hyper-service.sh (next to this script) as /data/adb/service.d/ios-hyper.sh: after every HyperOS start
#    it makes the menu's slot active again, so every power-on shows the menu (Volume Up / Down move, Power confirms)
# It does NOT switch slots now: ios-hyper-switch.sh does (Android's boot control service, as a system update does).
# Plain HyperOS again: touch /data/adb/ios-hyper.off (or delete /data/adb/service.d/ios-hyper.sh), then fastboot set_active with
# HyperOS's slot (a or b: the setup's last line says which).
# Undo: the same (or nothing: HyperOS's slot stays the active one until the switch).
set -e
MODE=install
case "${1:-}" in
--check) MODE=check; shift ;;
--check-boot) MODE=bootcheck; shift ;;
--check-switch) MODE=switchcheck; shift ;;
esac
CHECK=
case "$MODE" in
check|bootcheck|switchcheck) CHECK=1 ;;
esac
IMG=$1
WANT=$2
R=${IOS_HYPER_PHONE_ROOT:-}    # (the host test only, slot-test.sh: the phone's paths under a directory of its own)
BN=$R/dev/block/by-name
BK=$R/data/local/tmp/ios-hyper-backup
say() { echo "ios-hyper-setup: $*"; }
die() { echo "ios-hyper-setup: STOP: $*"; exit 1; }

[ "$(id -u)" = 0 ] || die "not root"
# (12-13) only the phone this is made for: another one (a Xiaomi 17 Pro, say) has other screens, cameras and firmware
# (2026-12-21) and the Xiaomi 17 Pro (pandora): the same SoC and partitions; the image must be the one built for this phone
# (ios-hyper-build.sh BOARD=, written into the image's label "ios-hyper BOARD DATE"; an image from before has no board in it)
DEVICE=$(getprop ro.product.device)
case "$DEVICE" in
popsicle|pandora) ;;
OP64DDL1)
	[ "$(getprop ro.product.model)" = PLZ110 ] && [ "$(getprop ro.boot.prjname)" = 25821 ] &&
		[ "$(getprop ro.build.version.ota)" = PLZ110_11.C.25_1250_202612042338 ] &&
		[ "$(getprop ro.boot.vbmeta.device_state)" = unlocked ] ||
		die "expected unlocked PLZ110 C.25 on slot A or B"
	DEVICE=fairlady ;;
*) die "unsupported device $DEVICE" ;;
esac
if [ "$DEVICE" != fairlady ]; then
	case "$MODE" in
	bootcheck|switchcheck) die "--$MODE is for PLZ110 only: nothing was changed" ;;
	esac
fi
RESTORE=
if [ "$DEVICE" = fairlady ]; then
	# C.25's boot image (c25.json). The active slot must be this exact
	# firmware; the inactive slot may hold any older firmware and is backed
	# up before it is replaced.
	stock_c25=243d55284f0a30f9d76bd8389a41f1167c79cd499ad76a9571f1a8395abf52d0
	# Host tests run against file-backed partitions; a real phone has R empty
	# and always uses the pinned firmware digest above.
	if [ -n "$R" ]; then
		stock_c25=${IOS_HYPER_TEST_STOCK_C25:-$stock_c25}
	fi
	backup=$R/data/adb/ios-hyper/stock
fi
for other in popsicle pandora fairlady; do
	[ "$other" = "$DEVICE" ] && continue
	if [ -f "$IMG" ] && grep -q -F "ios-hyper $other " "$IMG"; then
		die "$IMG was built for $other (BOARD=$other), this phone is $DEVICE: nothing was changed"
	fi
done
case $(getprop ro.boot.slot_suffix) in
	_a) H=a; M=b ;;        # H: HyperOS's slot, only read; M: the menu's
	_b) H=b; M=a ;;
	*) die "HyperOS does not say which slot it runs from: nothing was changed" ;;
esac
say "Android runs from slot $H: the menu goes into slot $M"
if [ "$IMG" = --restore ]; then
	[ "$DEVICE" = fairlady ] && [ "$#" = 1 ] || die "--restore is for PLZ110 only"
	RESTORE=1
	IMG=$backup/boot_$M.img
fi
case "$MODE" in
bootcheck|switchcheck)
	[ "$#" = 0 ] || die "--$MODE takes no image"
	IMG=
	WANT=
	SZ=
	;;
*)
	[ -f "$IMG" ] || die "no image $IMG"
	if [ -n "$WANT" ]; then
		GOT=$(sha256sum "$IMG" | cut -d' ' -f1)
		[ "$GOT" = "$WANT" ] || die "image checksum $GOT, expected $WANT"
	fi
	SZ=$(stat -c %s "$IMG")
	;;
esac
BSZ=$(blockdev --getsize64 $BN/boot_$M)
if [ -n "$IMG" ]; then
	[ "$SZ" -le "$BSZ" ] || die "image $SZ bytes > boot_$M $BSZ"
	head -c 8 "$IMG" | grep -q ANDROID! || die "not a boot image"
fi
# (the menu goes back to HyperOS by giving up its own slot: the other one must hold HyperOS, and nothing of ours)
head -c 8 $BN/boot_$H | grep -q ANDROID! || die "boot_$H, the slot HyperOS runs from, holds no boot image"
[ "$(dd if=$BN/boot_$H bs=1M skip=8 count=1 2>/dev/null | head -c 8)" != IOSHBOOT ] ||
	die "boot_$H, the slot HyperOS runs from, holds the boot menu: not going on"
if [ "$DEVICE" = fairlady ]; then
	# C.25 is fixed for this port, but ColorOS may be active in slot A or
	# B. Never mix firmware or activate a slot here; only boot_$M changes.
	if [ -z "$RESTORE" ]; then
		head -c 8 $BN/boot_$M | grep -q ANDROID! || die "boot_$M, the menu's slot, holds no boot image: not going on"
	fi
	[ "$BSZ" = 100663296 ] || die "boot_$M is not the PLZ110 96 MiB boot partition"
	if [ -n "$IMG" ]; then
		[ "$SZ" = "$BSZ" ] || die "expected a full PLZ110 boot image"
		[ -n "$RESTORE" ] || [ "${#WANT}" = 64 ] || die "expected the image's SHA-256"
	fi
	menu_label() { dd if="$1" bs=4096 skip=2048 count=1 2>/dev/null | dd bs=1 skip=64 count=19 2>/dev/null; }
	# The menu writes its logs and one-time wishes between 92 and 95 MiB plus
	# a few KiB (arch/arm64/boot/src/slot.c). Do not hash that mutable range;
	# cover the immutable first 92 MiB and the final 4 KiB (AVB footer).
	menu_stable() {
		{
			dd if="$1" bs=1M count=92 2>/dev/null
			dd if="$1" bs=4096 skip=24575 count=1 2>/dev/null
		} | sha256sum | cut -c1-64
	}
	first4k() { dd if="$1" bs=4096 count=1 2>/dev/null | sha256sum | cut -c1-64; }
	menu_state=$backup/menu_$M.sha256
	install_mark=$backup/.installing_boot_$M
	menu_record_ok() {
		[ -f "$menu_state" ] && [ ! -L "$menu_state" ] || return 1
		_record=$(awk 'NR == 1 {print $1}' "$menu_state" 2>/dev/null || true)
		[ "${#_record}" = 64 ] || return 1
		[ "$(menu_stable "$BN/boot_$M")" = "$_record" ]
	}
	interrupted_install() {
		[ -f "$install_mark" ] && [ ! -L "$install_mark" ] || return 1
		read -r _mark_stable _mark_first _mark_old < "$install_mark" 2>/dev/null || return 1
		[ "${#_mark_stable}" = 64 ] && [ "${#_mark_first}" = 64 ] &&
			[ "${#_mark_old}" = 64 ] || return 1
		[ "$_mark_old" = "$saved" ] || return 1
		# A sequential dd that stopped before the first 4 KiB still
		# overwrote the boot header: allow it. If the first 4 KiB is
		# present it must be our image, not an OTA or another boot.
		[ "$(first4k "$BN/boot_$M")" = "$_mark_first" ] && return 0
		head -c 8 "$BN/boot_$M" | grep -q ANDROID! && return 1
		return 0
	}
	if [ -n "$IMG" ] && [ -z "$RESTORE" ]; then
		[ "$(menu_label "$IMG")" = "ios-hyper fairlady " ] &&
			[ "$(dd if="$IMG" bs=4096 skip=2048 count=1 2>/dev/null | head -c 8)" = IOSHBOOT ] ||
			die "no fairlady menu for this boot partition"
		# An older image may autoboot boot_a only. The menu must look in
		# the slot this installation targets, or it will not find itself.
		dd if="$IMG" bs=4096 skip=1 count=2047 2>/dev/null | gzip -dc 2>/dev/null |
			LC_ALL=C tr '\0' '\n' | LC_ALL=C grep -E '^boot_[ab](,boot_[ab])*$' |
			grep -q -E "(^|,)boot_$M(,|$)" ||
			die "this image's autoboot list does not include boot_$M: build again with the current ios-hyper"
	fi
	if [ "$MODE" = check ] || [ "$MODE" = install ] || [ "$MODE" = switchcheck ]; then
		if [ -z "$RESTORE" ]; then
			[ "$(getprop ro.gsid.image_running)" != 1 ] &&
				[ "$(cat "$R/metadata/gsi/dsu/active")" = ioshyper ] &&
				[ -f "$R/metadata/gsi/dsu/ioshyper/complete" ] &&
				[ "$(gsi_tool status | sed -n '2p')" = disabled ] ||
				die "the ios-hyper DSU must be installed and disabled in ColorOS"
		fi
	fi
	ctl=android.hardware.boot.IBootControl/default
	slot_value() { service call "$ctl" "$@" | sed -n 's/.*00000000 \(0000000[0-9]\).*/\1/p'; }
	# The boot control interface (Android AIDL): 1 getActiveBootSlot,
	# 2 getCurrentSlot, 4 getSnapshotMergeStatus, 6 isSlotBootable,
	# 7 isSlotMarkedSuccessful. Slot numbers are 0 for A, 1 for B.
	h=1
	[ "$H" = a ] && h=0
	coloros_ready() {
		[ "$(getprop ro.boot.slot_suffix)" = "_$H" ] &&
			[ "$(slot_value 1)" = "0000000$h" ] &&
			[ "$(slot_value 2)" = "0000000$h" ] &&
			[ "$(slot_value 4)" = 00000000 ] &&
			[ "$(slot_value 6 i32 $h)" = 00000001 ] &&
			[ "$(slot_value 7 i32 $h)" = 00000001 ]
	}
	# The inactive slot must have its own complete low-level boot chain. It
	# may be an older version: only its completeness and image formats are
	# checked, never equality with the pinned original boot or a copy from
	# the active slot. UEFI is the fallback bootloader path and is required
	# before the menu may be selected.
	chain_required="xbl xbl_config abl tz hyp aop aop_config devcfg keymaster qupfw cpucp cpucp_dtb shrm uefi uefisecapp featenabler tz_qti_config tz_ac_config hyp_ac_config xbl_ac_config secretkeeper soccp tme_fw tme_config tme_seq_patch"
	# Non-zero bytes in an exact file range. Full 4 KiB blocks are read in
	# one dd; only an unaligned first or last block asks dd for at most a
	# block of bytes. Never point bs=1 at a whole firmware load segment.
	segment_used() {
		_seg_file=$1
		_seg_left=$3
		_seg_block=$(($2 / 4096))
		_seg_off=$(($2 % 4096))
		{
			if [ "$_seg_off" -gt 0 ]; then
				_seg_take=$((4096 - _seg_off))
				[ "$_seg_take" -le "$_seg_left" ] || _seg_take=$_seg_left
				dd if="$_seg_file" bs=4096 skip="$_seg_block" count=1 2>/dev/null |
					dd bs=1 skip="$_seg_off" count="$_seg_take" 2>/dev/null
				_seg_left=$((_seg_left - _seg_take))
				_seg_block=$((_seg_block + 1))
			fi
			if [ "$_seg_left" -ge 4096 ]; then
				_seg_blocks=$((_seg_left / 4096))
				dd if="$_seg_file" bs=4096 skip="$_seg_block" count="$_seg_blocks" 2>/dev/null
				_seg_block=$((_seg_block + _seg_blocks))
				_seg_left=$((_seg_left - _seg_blocks * 4096))
			fi
			if [ "$_seg_left" -gt 0 ]; then
				dd if="$_seg_file" bs=4096 skip="$_seg_block" count=1 2>/dev/null |
					dd bs=1 count="$_seg_left" 2>/dev/null
			fi
		} | LC_ALL=C tr -d '\0' | wc -c | tr -d ' '
	}
	elf64_ok() {
		_elf=$1
		_capacity=$(blockdev --getsize64 "$_elf")
		[ "$_capacity" -ge 64 ] || return 1
		# shellcheck disable=SC2046  # od prints whitespace-separated numbers on purpose
		set -- $(dd if="$_elf" bs=1 count=6 2>/dev/null | od -An -tu1)
		[ "$#" = 6 ] && [ "$1" = 127 ] && [ "$2" = 69 ] && [ "$3" = 76 ] && [ "$4" = 70 ] &&
			[ "$5" = 2 ] && [ "$6" = 1 ] || return 1
		# shellcheck disable=SC2046
		set -- $(dd if="$_elf" bs=1 skip=16 count=2 2>/dev/null | od -An -tu1)
		[ "$#" = 2 ] && [ "$1" = 2 ] && [ "$2" = 0 ] || return 1
		# shellcheck disable=SC2046
		set -- $(dd if="$_elf" bs=1 skip=32 count=8 2>/dev/null | od -An -tu8)
		[ "$#" = 1 ] && [ "$1" -ge 64 ] || return 1
		_phoff=$1
		# shellcheck disable=SC2046
		set -- $(dd if="$_elf" bs=1 skip=54 count=2 2>/dev/null | od -An -tu2)
		[ "$#" = 1 ] && [ "$1" = 56 ] || return 1
		# shellcheck disable=SC2046
		set -- $(dd if="$_elf" bs=1 skip=56 count=2 2>/dev/null | od -An -tu2)
		[ "$#" = 1 ] && [ "$1" -gt 0 ] || return 1
		_phnum=$1
		[ $((_phoff + _phnum * 56)) -le "$_capacity" ] || return 1
		_i=0
		_loads=0
		while [ "$_i" -lt "$_phnum" ]; do
			# p_type, p_flags, p_offset, p_vaddr, p_paddr, p_filesz,
			# p_memsz, p_align as fourteen little-endian 32-bit words.
			# shellcheck disable=SC2046
			set -- $(dd if="$_elf" bs=1 skip=$((_phoff + _i * 56)) count=56 2>/dev/null | od -An -tu4)
			[ "$#" = 14 ] || return 1
			_type=$1
			_off_lo=$3 _off_hi=$4
			_fs_lo=$9 _fs_hi=${10}
			_ms_lo=${11} _ms_hi=${12}
			if [ "$_type" = 1 ]; then
				[ "$_ms_hi" = 0 ] || return 1
				if [ "$_fs_lo" -gt 0 ]; then
					[ "$_off_hi" = 0 ] && [ "$_fs_hi" = 0 ] || return 1
					[ "$_ms_lo" -ge "$_fs_lo" ] || return 1
					[ $((_off_lo + _fs_lo)) -le "$_capacity" ] || return 1
					[ "$(segment_used "$_elf" "$_off_lo" "$_fs_lo")" -gt 0 ] || return 1
					_loads=$((_loads + 1))
				fi
			fi
			_i=$((_i + 1))
		done
		[ "$_loads" -gt 0 ] || return 1
		return 0
	}
	block_used() {
		[ "$(blockdev --getsize64 "$1")" -gt 0 ] &&
			[ "$(dd if="$1" bs=4096 count=1 2>/dev/null | LC_ALL=C tr -d '\0' | wc -c | tr -d ' ')" != 0 ]
	}
	check_boot_chain() {
		for _p in $chain_required; do
			_a=$BN/${_p}_$H
			_b=$BN/${_p}_$M
			[ -e "$_a" ] || die "slot $H has no $_p firmware (active C.25 partition missing)"
			[ -e "$_b" ] || die "slot $M has no $_p firmware: incomplete inactive boot chain"
			[ "$(blockdev --getsize64 "$_a")" -gt 0 ] &&
				[ "$(blockdev --getsize64 "$_a")" = "$(blockdev --getsize64 "$_b")" ] ||
				die "slot $M's $_p partition has the wrong size: incomplete inactive boot chain"
			block_used "$_a" || die "slot $H's $_p firmware is empty"
			block_used "$_b" || die "slot $M's $_p firmware is empty or zeroed: incomplete inactive boot chain"
		done
		for _p in xbl xbl_config abl uefi; do
			elf64_ok "$BN/${_p}_$M" ||
				die "slot $M's $_p is not a complete 64-bit ELF boot component: corrupt inactive boot chain"
		done
		_same=1
		for _p in $chain_required; do
			[ "$(sha256sum "$BN/${_p}_$H" | cut -c1-64)" = "$(sha256sum "$BN/${_p}_$M" | cut -c1-64)" ] ||
				_same=0
		done
		if [ "$_same" = 1 ]; then
			say "slot $M has the complete same boot chain as C.25 on slot $H"
		else
			say "slot $M has a complete boot chain of its own (different from C.25 on slot $H); it is not copied"
		fi
	}
	coloros_ready || die "need a healthy, active ColorOS C.25 on slot $H and no OTA"
	[ "$(blockdev --getro "$BN/boot_$M")" = 0 ] || die "boot_$M is read only"
	[ "$(sha256sum "$BN/boot_$H" | cut -c1-64)" = "$stock_c25" ] ||
		die "boot_$H is not stock PLZ110 C.25"
	if [ -z "$RESTORE" ]; then
		check_boot_chain
	fi
	original=$(sha256sum "$BN/boot_$M" | cut -c1-64)
	if [ -e "$backup/boot_$M.img" ]; then
		saved=
		if [ -f "$backup/SHA256SUMS" ] && [ ! -L "$backup/SHA256SUMS" ]; then
			saved=$(awk -v name="boot_$M.img" '$2 == name {print $1}' "$backup/SHA256SUMS" || true)
		fi
		[ -f "$backup/boot_$M.img" ] && [ ! -L "$backup/boot_$M.img" ] &&
			[ -f "$backup/SHA256SUMS" ] && [ ! -L "$backup/SHA256SUMS" ] &&
			[ "${#saved}" = 64 ] &&
			[ "$(head -c 8 "$backup/boot_$M.img")" = "ANDROID!" ] &&
			[ "$(stat -c %s "$backup/boot_$M.img")" = 100663296 ] &&
			[ "$(sha256sum "$backup/boot_$M.img" | cut -c1-64)" = "$saved" ] ||
			die "saved boot_$M failed verification"
		[ "$(menu_label "$BN/boot_$M")" = "ios-hyper fairlady " ] ||
			[ "$original" = "$saved" ] || interrupted_install ||
			die "boot_$M changed outside ios-hyper"
		if [ -n "$RESTORE" ]; then
			WANT=$saved
		fi
	else
		[ "$(menu_label "$BN/boot_$M")" != "ios-hyper fairlady " ] ||
			die "boot_$M holds a menu but has no saved original; restore it from your own backup first"
	fi
	if [ "$MODE" = switchcheck ]; then
		menu_record_ok ||
			die "boot_$M has no verified completion record or its menu is incomplete: install it again with the current ios-hyper-setup.sh"
		say "PLZ110: slot $M holds a recorded complete menu"
	fi
	if [ -n "$RESTORE" ]; then
		say "PLZ110: restore the saved boot_$M only. Keep ColorOS active and leave iOS data in the DSU."
		[ "$original" != "$saved" ] || { say "boot_$M is already the saved original"; exit 0; }
	else
		say "PLZ110: inactive boot_$M only. No firmware copy, automatic slot change or service."
	fi
	case "$MODE" in
	check|bootcheck|switchcheck) say "only checked: nothing was changed"; exit 0 ;;
	esac
	umask 077
	mkdir -p "$backup"
	if [ ! -e "$backup/boot_$M.img" ]; then
		dd if="$BN/boot_$M" of="$backup/boot_$M.tmp" bs=4M conv=fsync 2>/dev/null
		[ "$(sha256sum "$backup/boot_$M.tmp" | cut -c1-64)" = "$original" ] || die "backup did not verify"
		if [ -f "$backup/SHA256SUMS" ]; then
			grep -v "  boot_$M.img\$" "$backup/SHA256SUMS" > "$backup/SHA256SUMS.new" || true
		else
			: > "$backup/SHA256SUMS.new"
		fi
		printf '%s  boot_%s.img\n' "$original" "$M" >> "$backup/SHA256SUMS.new"
		mv "$backup/SHA256SUMS.new" "$backup/SHA256SUMS"
		mv "$backup/boot_$M.tmp" "$backup/boot_$M.img"
	fi
	[ -n "${saved:-}" ] || saved=$original
	coloros_ready || die "active slot or OTA state changed"
	[ "$(sha256sum "$BN/boot_$H" | cut -c1-64)" = "$stock_c25" ] ||
		die "ColorOS slot $H changed before the write"
	[ "$(sha256sum "$BN/boot_$M" | cut -c1-64)" = "$original" ] ||
		die "boot_$M changed before the write"
	[ "$(sha256sum "$IMG" | cut -c1-64)" = "$WANT" ] ||
		die "the image changed before the write"
	menu_img_stable=$(menu_stable "$IMG")
	menu_img_first=$(first4k "$IMG")
	# This marker survives a power loss or a broken connection during the
	# boot write. It proves that a later partial boot came from this
	# installer, so restore can still recover the verified original without
	# accepting an unrelated OTA or a manually changed boot.
	printf '%s %s %s\n' "$menu_img_stable" "$menu_img_first" "$saved" > "$install_mark.tmp"
	mv "$install_mark.tmp" "$install_mark"
	sync
	dd if="$IMG" of="$BN/boot_$M" bs=4M conv=fsync 2>/dev/null
	[ "$(sha256sum "$BN/boot_$M" | cut -c1-64)" = "$WANT" ] || die "boot_$M differs. Stay on ColorOS slot $H"
	[ "$(menu_stable "$BN/boot_$M")" = "$menu_img_stable" ] ||
		die "boot_$M's stable menu content differs. Stay on ColorOS slot $H"
	mkdir -p "$R/data/adb/ios-hyper"
	installer=$R/data/adb/ios-hyper/ios-hyper-setup.sh
	cp "$0" "$installer.tmp"
	chmod 700 "$installer.tmp"
	mv "$installer.tmp" "$installer"
	if [ -n "$RESTORE" ]; then
		rm -f "$menu_state" "$menu_state.tmp" "$install_mark"
	else
		printf '%s  boot_%s.img\n' "$menu_img_stable" "$M" > "$menu_state.tmp"
		mv "$menu_state.tmp" "$menu_state"
		rm -f "$install_mark"
	fi
	sync
	say "boot_$M verified. Boot Control still points at ColorOS slot $H"
	exit 0
fi

# (a menu built before 2026-12-19 looks for itself in boot_b only; the names are in its loader, in the packed kernel)
[ $M = b ] || dd if="$IMG" bs=4096 skip=1 count=2047 2>/dev/null | gzip -dc 2>/dev/null | grep -q boot_b,boot_a ||
	die "this build's menu only works in slot b, and here it goes into slot $M: build again with the newest ios-hyper"

for p in xbl xbl_config abl tz hyp uefi uefisecapp aop aop_config devcfg keymaster qupfw cpucp shrm tz_qti_config \
	tz_ac_config hyp_ac_config xbl_ac_config secretkeeper soccp tme_fw tme_config tme_seq_patch featenabler; do
	[ -e $BN/${p}_$H ] && [ -e $BN/${p}_$M ] || continue
	A=$(sha256sum $BN/${p}_$H | cut -c1-32); B=$(sha256sum $BN/${p}_$M | cut -c1-32)
	[ "$A" = "$B" ] || die "slot $M's $p differs from slot $H's: not going on (firmware versions)"
done
say "slot $M's core firmware is identical to slot $H's"
[ -z "$CHECK" ] || { say "only checked: nothing was changed"; exit 0; }

mkdir -p $BK
# (recovery: vbmeta chains it; an empty one = slot refused. vbmeta: the two slots' copies can differ in a few bytes on a
# phone whose firmware is the same in both, issue #11; HyperOS's is the one that starts it, with these partitions)
COPY="imagefv modem modemfirmware dsp bluetooth pdp_cdb vendor_boot init_boot dtbo recovery vbmeta"
for p in $COPY boot; do
	[ -e $BK/${p}_$M.img ] || dd if=$BN/${p}_$M of=$BK/${p}_$M.img bs=4M 2>/dev/null
done
chmod 644 $BK/*.img
say "slot $M backed up in $BK"

for p in $COPY; do
	A=$(sha256sum $BN/${p}_$H | cut -d' ' -f1); B=$(sha256sum $BN/${p}_$M | cut -d' ' -f1)
	if [ "$A" = "$B" ]; then say "$p: same in both slots"; continue; fi
	dd if=$BN/${p}_$H of=$BN/${p}_$M bs=4M conv=fsync 2>/dev/null
	B=$(sha256sum $BN/${p}_$M | cut -d' ' -f1)
	[ "$A" = "$B" ] || die "${p}_$M read back differs"
	say "$p: slot $H -> slot $M"
done

dd if="$IMG" of=$BN/boot_$M bs=4M conv=fsync 2>/dev/null
GOT=$(head -c "$SZ" $BN/boot_$M | sha256sum | cut -d' ' -f1)
[ "$GOT" = "$(sha256sum "$IMG" | cut -d' ' -f1)" ] || die "boot_$M read back differs"
say "boot_$M written ($SZ bytes) and read back"
SVC=$(dirname "$0")/ios-hyper-service.sh
[ -f "$SVC" ] || die "no $SVC next to this script"
cp "$SVC" $R/data/adb/service.d/ios-hyper.sh
chmod 755 $R/data/adb/service.d/ios-hyper.sh
say "menu return script installed: /data/adb/service.d/ios-hyper.sh"
say "done. Start iOS: sh ios-hyper-switch.sh   (back to plain HyperOS at any time: fastboot set_active $H)"

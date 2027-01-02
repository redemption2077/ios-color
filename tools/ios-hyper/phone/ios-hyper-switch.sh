#!/system/bin/sh
# ios-hyper-switch.sh -- run as root on Android: make the iOS boot menu's slot active, then restart.
# (the slot HyperOS does not run from: b, or a when HyperOS runs from b)
#   sh ios-hyper-switch.sh          switch and restart now
#   sh ios-hyper-switch.sh --no-reboot   switch only (the next restart shows the menu)
# Through Android's boot control service (setActiveBootSlot, as a system update switches slots). In the menu, HyperOS
# makes the bootloader return to HyperOS's slot by itself.
set -e
R=${IOS_HYPER_PHONE_ROOT:-}    # (the host test only, slot-test.sh: the phone's paths under a directory of its own)
S=android.hardware.boot.IBootControl/default
die() { echo "ios-hyper-switch: STOP: $*"; exit 1; }
[ "$(id -u)" = 0 ] || die "not root"
case $(getprop ro.boot.slot_suffix) in
	_a) H=a; M=b; N=1 ;;
	_b) H=b; M=a; N=0 ;;
	*) die "HyperOS does not say which slot it runs from" ;;
esac
[ "$(dd if=$R/dev/block/by-name/boot_$M bs=1M skip=8 count=1 2>/dev/null | head -c 8)" = IOSHBOOT ] ||
	die "boot_$M does not hold the boot menu (run ios-hyper-setup.sh first)"
case $(getprop ro.product.device) in
	popsicle|pandora) ;;
	OP64DDL1)
		[ "$(getprop ro.product.model)" = PLZ110 ] &&
			[ "$(getprop ro.boot.prjname)" = 25821 ] &&
			[ "$(getprop ro.build.version.ota)" = PLZ110_11.C.25_1250_202612042338 ] &&
			[ "$(getprop ro.boot.vbmeta.device_state)" = unlocked ] ||
			die "expected unlocked PLZ110 C.25 on slot A or B"
		[ "$(dd if="$R/dev/block/by-name/boot_$M" bs=4096 skip=2048 count=1 2>/dev/null | dd bs=1 skip=64 count=19 2>/dev/null)" = "ios-hyper fairlady " ] ||
			die "boot_$M has no fairlady menu"
		[ "$(getprop ro.gsid.image_running)" != 1 ] &&
			[ "$(cat "$R/metadata/gsi/dsu/active")" = ioshyper ] &&
			[ -f "$R/metadata/gsi/dsu/ioshyper/complete" ] &&
			[ "$(gsi_tool status | sed -n '2p')" = disabled ] || die "expected the disabled ios-hyper DSU"
		slot_value() { service call "$S" "$@" | sed -n 's/.*00000000 \(0000000[0-9]\).*/\1/p'; }
		h=1
		[ "$H" = a ] && h=0
		[ "$(slot_value 1)" = "0000000$h" ] && [ "$(slot_value 2)" = "0000000$h" ] &&
			[ "$(slot_value 4)" = 00000000 ] && [ "$(slot_value 6 i32 $h)" = 00000001 ] &&
			[ "$(slot_value 7 i32 $h)" = 00000001 ] ||
			die "need a healthy, active ColorOS C.25 on slot $H and no OTA"
		stock_c25=243d55284f0a30f9d76bd8389a41f1167c79cd499ad76a9571f1a8395abf52d0
		# Host tests run against file-backed partitions; a real phone has R
		# empty and always uses the pinned C.25 digest.
		if [ -n "$R" ]; then
			stock_c25=${IOS_HYPER_TEST_STOCK_C25:-$stock_c25}
		fi
		[ "$(sha256sum "$R/dev/block/by-name/boot_$H" | cut -c1-64)" = "$stock_c25" ] ||
			die "boot_$H is not stock PLZ110 C.25" ;;
	*) die "unsupported device" ;;
esac
service call $S 9 i32 $N > /dev/null
ACTIVE=$(service call $S 1 | sed -n 's/.*00000000 \(0000000[01]\).*/\1/p')
[ "$ACTIVE" = "0000000$N" ] || die "slot $M did not become active (getActiveBootSlot: $ACTIVE)"
echo "ios-hyper-switch: slot $M active"
[ "$1" = "--no-reboot" ] && exit 0
sync
reboot

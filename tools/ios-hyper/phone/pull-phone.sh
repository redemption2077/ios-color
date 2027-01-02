#!/bin/bash
# tools/ios-hyper/phone/pull-phone.sh OUT
# OnePlus 15T uses ColorOS C.25. Its read-only subset is listed below, in the fairlady branch.
# Xiaomi phones use HyperOS. Copy from YOUR phone with USB debugging on and root through KernelSU /
# Magisk granted to "Shell". The build needs the firmware of the modem, audio DSP, Wi-Fi/Bluetooth
# chip and GPU, the sensor hub's files, the audio DSP's calibration database, the phone's own calibration and Wi-Fi address, the modem's file-system
# partitions, the UEFI partition (its drivers), HyperOS' boot partition (its verification block) and the device tree.
#
# READ ONLY: nothing is written on the phone. OUT keeps the phone's
# paths; then: python3 tools/ios-hyper/phone/arrange-phone-files.py OUT ARRANGED.
# What is in OUT is Xiaomi's, Qualcomm's and your phone's own: keep it on your computer, never publish it.
set -euo pipefail
OUT=${1:?usage: pull-phone.sh OUT}
[ ! -e "$OUT" ] || { echo "pull-phone.sh: $OUT exists: give a new folder" >&2; exit 1; }
command -v adb > /dev/null || { echo "pull-phone.sh: no adb (Android platform-tools)" >&2; exit 1; }
# (tr -d '\r': Windows' adb.exe, used from WSL, ends its lines with CR LF)
state=$(adb get-state 2>/dev/null | tr -d '\r' || true)
[ "$state" = device ] || { echo "pull-phone.sh: no Android phone on adb (USB debugging on, this computer allowed?)" >&2; exit 1; }
DEVICE=$(adb shell getprop ro.product.device | tr -d '\r')
case "$DEVICE" in
popsicle|pandora) ;;     # Xiaomi 17 Pro Max, Xiaomi 17 Pro: the same SM8850 and the same places for everything below
OP64DDL1)
	# ColorOS uses an internal product ID, not the bootloader's board name.
	prop() { adb shell getprop "$1" | tr -d '\r'; }
	[ "$(prop ro.product.model)" = PLZ110 ] && [ "$(prop ro.soc.model)" = SM8850 ] &&
		[ "$(prop ro.build.version.ota)" = PLZ110_11.C.25_1250_202612042338 ] &&
		[ "$(prop ro.boot.prjname):$(prop ro.boot.dtb_idx):$(prop ro.boot.dtbo_idx)" = 25821:8:4 ] ||
		{ echo "pull-phone.sh: expected a PLZ110 C.25, DT 8/4" >&2; exit 1; }
	DEVICE=fairlady
	umask 077 ;;
*) echo "pull-phone.sh: unsupported Android device: $DEVICE" >&2; exit 1 ;;
esac
su_() { adb exec-out su -c "$1"; }
[ "$(su_ 'id -u' | tr -d '\r')" = 0 ] || { echo "pull-phone.sh: no root for the shell (grant \"Shell\" in KernelSU/Magisk)" >&2; exit 1; }
mkdir -p "$OUT/partitions" "$OUT/sys/firmware"
echo "$DEVICE" > "$OUT/device"     # (arrange-phone-files.py: the build's BOARD must be this phone)
slot=$(adb shell getprop ro.boot.slot_suffix | tr -d '\r')
case $slot in _a|_b) ;; *) echo "pull-phone.sh: unknown Android slot '$slot'" >&2; exit 1 ;; esac
if [ "$DEVICE" = fairlady ]; then
	# The C.25 GPU firmware (including ZAP) is entirely in vendor.
	# No modem NV, pairing keys or inactive slot is read.
	mkdir -p "$OUT/vendor/firmware"
	for f in gen80200_aqe.fw gen80200_gmu.bin gen80200_sqe.fw gen80200_zap.mbn; do
		su_ "cat /vendor/firmware/$f" > "$OUT/vendor/firmware/$f"
	done
	# C.25's modem and ADSP segments share one FAT image. The ODM WLAN
	# overlay and the Bluetooth firmware are distinct from Xiaomi's.
	for d in vendor/firmware_mnt/image vendor/bt_firmware/image odm/etc/wifi/peach vendor/etc/sensors odm/etc/acdbdata; do
		su_ "tar -cf - -C / $d" | tar -xf - -C "$OUT"
	done
	for part in boot vendor_boot dtbo uefi; do
		src=/dev/block/by-name/$part$slot
		dst=$OUT/partitions/$part$slot.img
		su_ "cat $src" > "$dst"
		[ "$(wc -c < "$dst")" -eq "$(su_ "blockdev --getsize64 $src" | tr -d '\r')" ] ||
			{ echo "pull-phone.sh: short $part" >&2; exit 1; }
	done
	su_ 'cat /sys/firmware/fdt' > "$OUT/sys/firmware/fdt"
	# Capture the relation between ColorOS UTC and the free-running PMIC
	# counter in one shell. No clock or alarm registers are set.
	if su_ 'cat /sys/class/rtc/rtc0/name' | grep -q 'pmk8850@0:rtc@6100'; then
		su_ 'date +%s; cat /sys/class/rtc/rtc0/since_epoch; date +%s' > "$OUT/rtc.sample"
	fi
	# The I2C driver name is generic. Keep only the identified gauge model.
	if su_ 'cat /proc/devinfo/gauge' | grep -Eiq '^Device version:[[:space:]]+nfg8011b[[:space:]]*$'; then
		printf 'nfg8011b\n' > "$OUT/gauge"
	fi
	# C.25 uses NV, not Xiaomi's persist/wlan file. The regular interface
	# address is randomized per network. Only accept the permanent one.
	if [ "$(su_ 'cat /sys/class/net/wlan0/device/vendor /sys/class/net/wlan0/device/device' | tr -d '\r\n')" = 0x17cb0x110e ]; then
		su_ 'ethtool -P wlan0' > "$OUT/wlan0.permanent"
		su_ 'cmd wifi get-country-code' > "$OUT/wlan0.country"
	else
		echo "pull-phone.sh: Peach not enumerated. Turn on Wi-Fi in ColorOS and pull again to include it." >&2
	fi
	# The primary SoC property names Ganges even on the Brahma SKU.
	# Read only the local controller address and its factory radio data.
	if [ "$(su_ 'getprop persist.vendor.qcom.bluetooth.sec_soc'):$(su_ 'getprop persist.vendor.qcom.bluetooth.soc.productid')" = brahma:33 ] &&
	   su_ 'test -s /data/vendor/bluetooth/calibration.bin'; then
		mkdir -p "$OUT/data/vendor/bluetooth"
		su_ 'cat /data/vendor/bluetooth/calibration.bin' > "$OUT/data/vendor/bluetooth/calibration.bin"
		su_ 'settings get secure bluetooth_address' > "$OUT/bluetooth.address"
		su_ 'getprop persist.vendor.service.bdroid.bdaddr' > "$OUT/bluetooth.controller"
	else
		echo "pull-phone.sh: no C.25 Brahma calibration. Enable Bluetooth once in ColorOS to include it." >&2
	fi
	[ "$(prop ro.boot.slot_suffix)" = "$slot" ] || exit 1
	printf '%s %s %s\n' PLZ110 "$(prop ro.build.version.ota)" "$slot" > "$OUT/SOURCE.txt"
	echo "pull-phone.sh: PLZ110 C.25 $slot, firmware and live device tree in $OUT"
	exit 0
fi

# folders, with the phone's paths (links kept as links: arrange-phone-files.py leaves them out)
for d in /vendor/firmware_mnt/image /vendor/firmware /odm/firmware /vendor/bt_firmware/image /vendor/modem_firmware/image \
	/odm/etc/sensors/config /vendor/etc/sensors /mnt/vendor/persist/sensors /mnt/vendor/persist/wlan /odm/etc/acdbdata; do
	echo "  $d"
	su_ "tar -cf - -C / ${d#/}" | tar -xf - -C "$OUT" || { echo "pull-phone.sh: could not copy $d" >&2; exit 1; }
done
mkdir -p "$OUT/data/vendor/bluetooth"
su_ 'cat /data/vendor/bluetooth/calibration.bin' > "$OUT/data/vendor/bluetooth/calibration.bin"

# partitions (of the slot HyperOS runs from: the other one may be empty), each read whole
for part in uefi$slot boot$slot modemst1 modemst2 fsg fsc; do
	echo "  partition $part"
	su_ "cat /dev/block/by-name/$part" > "$OUT/partitions/$part.img"
	want=$(su_ "blockdev --getsize64 /dev/block/by-name/$part" | tr -d '\r')
	[ "$(stat -c %s "$OUT/partitions/$part.img")" = "$want" ] ||
		{ echo "pull-phone.sh: $part: $(stat -c %s "$OUT/partitions/$part.img") bytes copied, the partition has $want" >&2; exit 1; }
done
su_ 'cat /sys/firmware/fdt' > "$OUT/sys/firmware/fdt"
echo "  HyperOS $(adb shell getprop ro.build.version.incremental | tr -d '\r')" > "$OUT/SOURCE.txt"
chmod -R u+w "$OUT"
echo "pull-phone.sh: $OUT ($(du -sh "$OUT" | cut -f1)). Next: python3 tools/ios-hyper/phone/arrange-phone-files.py $OUT ARRANGED"

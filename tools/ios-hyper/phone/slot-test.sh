#!/bin/bash
# tools/ios-hyper/phone/slot-test.sh: the scripts that run on the phone (setup, switch, service, restart-to-ios), as they
# are, on a pretend phone whose partitions are files in a temporary folder: once with HyperOS in slot a, once in slot b with
# an empty slot a (GitHub issue 14). After each: what is in the menu's slot, that HyperOS's slot was not touched, which
# slot was made active, and the refusals. No phone needed; nothing is written anywhere else.
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
bad=0
export T IOS_HYPER_PHONE_ROOT=$T/phone
BN=$T/phone/dev/block/by-name
COPIED="imagefv modem modemfirmware dsp bluetooth pdp_cdb vendor_boot init_boot dtbo recovery vbmeta"
CHAIN="xbl xbl_config abl tz hyp aop aop_config devcfg keymaster qupfw cpucp cpucp_dtb shrm uefi uefisecapp featenabler tz_qti_config tz_ac_config hyp_ac_config xbl_ac_config secretkeeper soccp tme_fw tme_config tme_seq_patch"

# one valid little-endian ELF64 executable for every core boot component
python3 - "$T/elf64" <<'PY'
import struct, sys
data = bytearray(9000)
data[:4] = b'\x7fELF'
data[4] = 2                       # ELFCLASS64
data[5] = 1                       # ELFDATA2LSB
data[6] = 1                       # EV_CURRENT
struct.pack_into('<H', data, 16, 2)   # ET_EXEC
struct.pack_into('<H', data, 18, 40)  # AArch64 (xbl_config uses a custom value; only the header shape is checked)
struct.pack_into('<Q', data, 32, 64)  # e_phoff
struct.pack_into('<H', data, 54, 56)  # e_phentsize
struct.pack_into('<H', data, 56, 1)   # e_phnum
data[64:] = bytes((i * 37 + 11) & 0xff for i in range(len(data) - 64))
struct.pack_into('<IIQQQQQQ', data, 64, 1, 5, 4096, 0, 0, 4096, 4096, 4096)
open(sys.argv[1], 'wb').write(data)
PY

mkdir "$T/bin"
stub() { printf '#!/bin/sh\n%s\n' "$2" > "$T/bin/$1"; chmod +x "$T/bin/$1"; }
stub id 'echo 0'
stub sleep ''
stub svc 'echo "svc $*" >> "$T/log"'
stub reboot 'echo "reboot" >> "$T/log"'
stub blockdev 'wc -c < "$2" | tr -d " "'
# the phone's toybox stat; macOS' stat has no -c
stub stat 'for f; do :; done; wc -c < "$f" | tr -d " "'
# shellcheck disable=SC2016
stub getprop '. "$T/props"; case $1 in ro.product.device) echo popsicle ;; ro.boot.slot_suffix) echo "$slot" ;; sys.boot_completed) echo 1 ;; esac'
# (the boot control service: transaction 9 makes a slot active, 1 says which is)
# shellcheck disable=SC2016
stub service 'case $3 in 9) echo "$5" > "$T/active" ;; 1) echo "Result: Parcel(00000000 0000000$(cat "$T/active"))" ;; esac'
PATH=$T/bin:$PATH

# an image as ios-hyper-build.sh's: "ANDROID!", the packed kernel with the loader's partition names at 4 KB, the bundle at 8 MB
image() { # FILE NAMES
	{ printf 'ANDROID!'; head -c 4088 /dev/zero; { head -c 5000 /dev/urandom; printf 'autoboot\0%s\0' "$2"; } | gzip -c; } > "$1"
	printf 'IOSHBOOT' | dd of="$1" bs=1M seek=8 conv=notrunc 2> /dev/null
	head -c 300000 /dev/urandom >> "$1"
	truncate -s 96M "$1"
}
image "$T/new.img" boot_b,boot_a
image "$T/old.img" boot_b
image "$T/fairlady-old.img" boot_a
printf 'ios-hyper fairlady ' | dd of="$T/fairlady-old.img" bs=1 seek=8388672 conv=notrunc 2>/dev/null
old_digest=$(sha256sum "$T/fairlady-old.img" | cut -c1-64)
menu_sum() { { dd if="$1" bs=1M count=92 2>/dev/null; dd if="$1" bs=4096 skip=24575 count=1 2>/dev/null; } | sha256sum | cut -c1-64; }
first4k() { dd if="$1" bs=4096 count=1 2>/dev/null | sha256sum | cut -c1-64; }

# a slot as the boot control service counts them
number() { if [ "$1" = a ]; then echo 0; else echo 1; fi; }
phone() { # HYPEROS MENU
	H=$1 M=$2
	rm -rf "$T/phone"; mkdir -p "$BN" "$T/phone/data/local/tmp" "$T/phone/data/adb/service.d"
	echo "slot=_$H" > "$T/props"; number "$H" > "$T/active"; cp "$T/active" "$T/current"; echo 0 > "$T/merge"; : > "$T/log"
	for p in $CHAIN; do
		case " $CHAIN " in
		*" $p "*) cp "$T/elf64" "$BN/${p}_a" ;;
		*) head -c 9000 /dev/urandom > "$BN/${p}_a" ;;
		esac
		cp "$BN/${p}_a" "$BN/${p}_b"
	done
	for p in $COPIED; do head -c 70000 /dev/urandom > "$BN/${p}_$H"; head -c 70000 /dev/zero > "$BN/${p}_$M"; done
	{ printf 'ANDROID!'; head -c 9000000 /dev/urandom; } > "$BN/boot_$H"; truncate -s 96M "$BN/boot_$H" "$BN/boot_$M"
	sums > "$T/before"
}
# HyperOS's slot, whole
sums() { (cd "$BN" && sha256sum ./*_"$H"); }
ok() { echo "ok   $*"; }
fail() { echo "FAIL $*"; sed 's/^/     /' "$T/said"; bad=1; }
check() { local name=$1; shift; if "$@"; then ok "$name"; else fail "$name"; fi; }
run() { sh "$HERE/$1" "${@:2}" > "$T/said" 2>&1; }
refused() { # NAME WORDS SCRIPT...
	local name=$1 words=$2 sum; shift 2
	sum=$(cat "$BN"/* | sha256sum)
	if ! run "$@" && grep -q "$words" "$T/said" && [ "$sum" = "$(cat "$BN"/* | sha256sum)" ]; then ok "$name"; else fail "$name"; fi
}
untouched() { [ "$(sums)" = "$(cat "$T/before")" ]; }
copied() { local p; for p in $COPIED; do cmp -s "$BN/${p}_a" "$BN/${p}_b" || return 1; done; }
active() { [ "$(cat "$T/active")" = "$(number "$1")" ]; }
service_ran() { # the service works in the background: its log line, or a moment without one
	sh "$HERE/ios-hyper-service.sh" > "$T/said" 2>&1
	for _ in $(seq 40); do [ ! -s "$T/phone/data/adb/ios-hyper.log" ] || return 0; /bin/sleep 0.05; done
	return 1
}

for way in "a b" "b a"; do
	# shellcheck disable=SC2086
	phone $way
	echo "--- HyperOS in slot $H, slot $M empty"
	refused "switch before the setup" "does not hold the boot menu" ios-hyper-switch.sh --no-reboot
	check "the service does nothing without a menu" eval '! service_ran && active $H'
	run ios-hyper-setup.sh --check "$T/new.img"; check "--check passes" [ $? = 0 ]
	check "--check wrote nothing" eval 'untouched && [ "$(head -c 8 "$BN/boot_$M" | tr -d "\0")" = "" ]'
	run ios-hyper-setup.sh "$T/new.img" "$(sha256sum "$T/new.img" | cut -c1-64)"; check "the setup" [ $? = 0 ]
	check "the menu is in boot_$M" cmp -s "$T/new.img" "$BN/boot_$M"
	check "slot $M has HyperOS's firmware" copied
	check "HyperOS's slot is as it was" untouched
	check "still HyperOS's slot that starts" active "$H"
	check "slot $M's backup is the empty one" eval '[ "$(wc -c < "$T/phone/data/local/tmp/ios-hyper-backup/modem_$M.img" | tr -d " ")" = 70000 ] && [ "$(tr -d "\0" < "$T/phone/data/local/tmp/ios-hyper-backup/modem_$M.img" | wc -c | tr -d " ")" = 0 ]'
	run ios-hyper-switch.sh --no-reboot; check "switch: slot $M starts" eval '[ $? = 0 ] && active $M'
	number "$H" > "$T/active"
	check "the service makes the menu's slot active again" eval 'service_ran && active $M'
	number "$H" > "$T/active"; rm "$T/phone/data/adb/ios-hyper.log"
	run restart-to-ios.sh
	check "restart-to-ios: the wish in boot_$M, slot $M starts, a restart" eval \
		'[ "$(dd if="$BN/boot_$M" bs=1M skip=95 count=1 2> /dev/null | head -c 11)" = IOSHNEXTios ] && active $M && grep -q reboot "$T/log"'
	check "HyperOS's slot is still as it was" untouched
	# a HyperOS update puts a HyperOS where the menu was: the service leaves the slots alone
	cp "$BN/boot_$H" "$BN/boot_$M"; rm -f "$T/phone/data/adb/ios-hyper.log"
	number "$H" > "$T/active"
	check "the service leaves another HyperOS alone" eval '! service_ran && active $H'
	head -c 9000 /dev/urandom > "$BN/tz_$M"
	refused "other core firmware in slot $M" "slot $M's tz differs from slot $H's" ios-hyper-setup.sh "$T/new.img"
	cp "$BN/tz_$H" "$BN/tz_$M"; cp "$T/new.img" "$BN/boot_$H"
	refused "the menu in HyperOS's own slot" "holds the boot menu" ios-hyper-setup.sh "$T/new.img"
done
phone b a; refused "an old build into slot a" "only works in slot b" ios-hyper-setup.sh "$T/old.img"
phone a b; run ios-hyper-setup.sh "$T/old.img"; check "an old build into slot b, as before" eval '[ $? = 0 ] && cmp -s "$T/old.img" "$BN/boot_b"'
phone a b; refused "PLZ110 boot preflight on a Xiaomi" "is for PLZ110 only" ios-hyper-setup.sh --check-boot
phone b a; refused "PLZ110 switch preflight on a Xiaomi" "is for PLZ110 only" ios-hyper-setup.sh --check-switch
echo "slot=" > "$T/props"; refused "no slot said" "does not say which slot" ios-hyper-setup.sh "$T/new.img"
# OnePlus 15T C.25, either ColorOS slot. The active boot is stock C.25 and
# the inactive one may hold any older firmware. Setup may only replace the
# inactive boot and must leave ColorOS's slot untouched.
for way in "b a" "a b"; do
	# shellcheck disable=SC2086
	phone $way
	echo "--- OnePlus 15T C.25, ColorOS in slot $H, menu slot $M"
	# shellcheck disable=SC2016
	stub getprop '. "$T/props"
case "$1" in
	ro.product.device) echo OP64DDL1 ;;
	ro.product.model) echo PLZ110 ;;
	ro.boot.prjname) echo 25821 ;;
	ro.build.version.ota) cat "$T/ota" ;;
	ro.boot.vbmeta.device_state) echo unlocked ;;
	ro.boot.slot_suffix) echo "$slot" ;;
	sys.boot_completed) echo 1 ;;
esac'
	echo PLZ110_11.C.25_1250_202612042338 > "$T/ota"
	# shellcheck disable=SC2016
	stub blockdev 'case "$1" in --getro) echo 0 ;; *) wc -c < "$2" | tr -d " " ;; esac'
	stub gsi_tool 'printf "installed\ndisabled\n"'
	# shellcheck disable=SC2016
	stub service 'case "$3" in
	9) echo "$5" > "$T/active" ;;
	1) echo "Result: Parcel(00000000 0000000$(cat "$T/active"))" ;;
	2) echo "Result: Parcel(00000000 0000000$(cat "$T/current"))" ;;
	4) echo "Result: Parcel(00000000 0000000$(cat "$T/merge"))" ;;
	6|7) [ "$5" = "$(cat "$T/current")" ] && echo "Result: Parcel(00000000 00000001)" || echo "Result: Parcel(00000000 00000000)" ;;
esac'
	# boot_H is the C.25 stock boot; boot_M is an arbitrary older boot that
	# must be backed up. The test's file-backed phone reports boot_H's digest
	# as the pinned C.25 constant used by setup and switch.
	{ printf 'ANDROID!'; head -c 9000000 /dev/urandom; } > "$BN/boot_$H"; truncate -s 96M "$BN/boot_$H"
	{ printf 'ANDROID!'; head -c 9000000 /dev/urandom; } > "$BN/boot_$M"; truncate -s 96M "$BN/boot_$M"
	cp "$BN/boot_$H" "$T/boot_h.bak"; cp "$BN/boot_$M" "$T/boot_m.bak"
	IOS_HYPER_TEST_STOCK_C25=$(sha256sum "$BN/boot_$H" | cut -c1-64)
	export IOS_HYPER_TEST_STOCK_C25
	sums > "$T/before"
	image "$T/fairlady.img" boot_a,boot_b
	printf 'ios-hyper fairlady ' | dd of="$T/fairlady.img" bs=1 seek=8388672 conv=notrunc 2>/dev/null
	digest=$(sha256sum "$T/fairlady.img" | cut -c1-64)
	# No DSU exists yet: this is the check install-system runs before it
	# allocates any space.
	run ios-hyper-setup.sh --check-boot; check "menu preflight before a DSU" [ $? = 0 ]
	check "--check-boot wrote nothing" eval 'untouched && [ ! -e "$T/phone/data/adb/ios-hyper/stock" ]'
	cp "$BN/xbl_$H" "$BN/xbl_$M"
	printf X | dd of="$BN/xbl_$M" bs=1 seek=8000 conv=notrunc 2>/dev/null
	run ios-hyper-setup.sh --check-boot
	check "a different complete inactive boot chain is accepted" eval '[ $? = 0 ] && grep -q "complete boot chain of its own" "$T/said"'
	cp "$BN/xbl_$H" "$BN/xbl_$M"
	mv "$BN/xbl_$M" "$T/xbl.save"
	refused "missing inactive XBL" "incomplete inactive boot chain" ios-hyper-setup.sh --check-boot
	mv "$T/xbl.save" "$BN/xbl_$M"
	mv "$BN/xbl_$H" "$T/xbl.active.save"
	refused "incomplete active XBL is named as such" "active C.25 partition missing" ios-hyper-setup.sh --check-boot
	mv "$T/xbl.active.save" "$BN/xbl_$H"
	head -c 9000 /dev/zero > "$BN/xbl_config_$M"
	refused "zeroed inactive XBL_CONFIG" "empty or zeroed" ios-hyper-setup.sh --check-boot
	cp "$BN/xbl_config_$H" "$BN/xbl_config_$M"
	head -c 9000 /dev/urandom > "$BN/uefi_$M"
	refused "corrupt inactive UEFI" "not a complete 64-bit ELF" ios-hyper-setup.sh --check-boot
	cp "$BN/uefi_$H" "$BN/uefi_$M"
	cp "$T/elf64" "$BN/xbl_$M"
	dd if=/dev/zero of="$BN/xbl_$M" bs=1 seek=4096 count=4096 conv=notrunc 2>/dev/null
	refused "inactive XBL with a zeroed load segment" "not a complete 64-bit ELF" ios-hyper-setup.sh --check-boot
	cp "$BN/xbl_$H" "$BN/xbl_$M"
	mkdir -p "$T/phone/metadata/gsi/dsu/ioshyper"
	echo ioshyper > "$T/phone/metadata/gsi/dsu/active"
	touch "$T/phone/metadata/gsi/dsu/ioshyper/complete"
	refused "switch before the setup" "does not hold the boot menu" ios-hyper-switch.sh --no-reboot
	refused "no restore without a backup" "no image" ios-hyper-setup.sh --restore
	refused "wrong menu label" "no fairlady menu" ios-hyper-setup.sh "$T/old.img" "$(sha256sum "$T/old.img" | cut -c1-64)"
	# A pending OTA already points the bootloader at the other slot.
	echo "$(number "$M")" > "$T/active"
	refused "pending OTA" "need a healthy, active ColorOS C.25" ios-hyper-setup.sh --check "$T/fairlady.img" "$digest"
	echo "$(number "$H")" > "$T/active"
	echo 1 > "$T/merge"
	refused "snapshot merge pending" "need a healthy, active ColorOS C.25" ios-hyper-setup.sh --check "$T/fairlady.img" "$digest"
	echo 0 > "$T/merge"
	cp "$BN/boot_$M" "$BN/boot_$H"
	refused "active boot is not C.25" "is not stock PLZ110 C.25" ios-hyper-setup.sh --check "$T/fairlady.img" "$digest"
	cp "$T/boot_h.bak" "$BN/boot_$H"
	echo PLZ110_11.C.26_1250_202612042338 > "$T/ota"
	refused "not C.25" "expected unlocked PLZ110 C.25" ios-hyper-setup.sh --check "$T/fairlady.img" "$digest"
	echo PLZ110_11.C.25_1250_202612042338 > "$T/ota"
	mv "$T/phone/metadata/gsi/dsu/ioshyper/complete" "$T/complete.bak"
	refused "no DSU" "ios-hyper DSU must be installed" ios-hyper-setup.sh --check "$T/fairlady.img" "$digest"
	mv "$T/complete.bak" "$T/phone/metadata/gsi/dsu/ioshyper/complete"
	run ios-hyper-setup.sh --check "$T/fairlady.img" "$digest"; check "--check passes" [ $? = 0 ]
	check "--check wrote nothing" eval 'untouched && [ ! -e "$T/phone/data/adb/ios-hyper/stock" ] && cmp -s "$BN/boot_$M" "$T/boot_m.bak"'
	if [ "$M" = b ]; then
		# A backup for the other slot must survive the new slot's backup.
		mkdir -p "$T/phone/data/adb/ios-hyper/stock"
		cp "$T/boot_m.bak" "$T/phone/data/adb/ios-hyper/stock/boot_a.img"
		printf '%s  boot_a.img\n' "$(sha256sum "$T/boot_m.bak" | cut -c1-64)" > "$T/phone/data/adb/ios-hyper/stock/SHA256SUMS"
	fi
	run ios-hyper-setup.sh "$T/fairlady.img" "$digest"; check "the setup" [ $? = 0 ]
	check "the menu is in boot_$M" cmp -s "$T/fairlady.img" "$BN/boot_$M"
	check "ColorOS slot $H is as it was" untouched
	check "ColorOS slot $H stays active" active "$H"
	check "no automatic slot switch" eval '! service_ran && active $H'
	check "slot $M's original is backed up" eval 'cmp -s "$T/boot_m.bak" "$T/phone/data/adb/ios-hyper/stock/boot_$M.img" && grep -q "  boot_$M.img\$" "$T/phone/data/adb/ios-hyper/stock/SHA256SUMS"'
	if [ "$M" = b ]; then
		check "the other slot's backup is kept" eval 'grep -q "  boot_a.img\$" "$T/phone/data/adb/ios-hyper/stock/SHA256SUMS" && cmp -s "$T/boot_m.bak" "$T/phone/data/adb/ios-hyper/stock/boot_a.img"'
	fi
	refused "no Xiaomi restart shortcut" "boot menu" restart-to-ios.sh
	check "the completed menu has its own digest record" eval '[ -s "$T/phone/data/adb/ios-hyper/stock/menu_$M.sha256" ]'
	mv "$T/phone/data/adb/ios-hyper/stock/menu_$M.sha256" "$T/menu.sha.save"
	refused "switch requires a completion record" "no verified completion record" ios-hyper-switch.sh --no-reboot
	mv "$T/menu.sha.save" "$T/phone/data/adb/ios-hyper/stock/menu_$M.sha256"
	cp "$T/fairlady.img" "$T/menu.img.save"
	printf X | dd of="$BN/boot_$M" bs=1 seek=4096 conv=notrunc 2>/dev/null
	refused "switch refuses an incomplete menu" "no verified completion record" ios-hyper-switch.sh --no-reboot
	cp "$T/menu.img.save" "$BN/boot_$M"
	cp "$BN/xbl_$M" "$T/xbl.menu.save"
	printf X | dd of="$BN/xbl_$M" bs=1 seek=0 conv=notrunc 2>/dev/null
	refused "switch rechecks the inactive boot chain" "not a complete 64-bit ELF" ios-hyper-switch.sh --no-reboot
	cp "$T/xbl.menu.save" "$BN/xbl_$M"
	# The menu may write its own log there; this must not invalidate the
	# immutable record and block a later start.
	head -c 4096 /dev/urandom | dd of="$BN/boot_$M" bs=1M seek=93 conv=notrunc 2>/dev/null
	run ios-hyper-switch.sh --no-reboot; check "switch: slot $M starts" eval '[ $? = 0 ] && active $M'
	number "$H" > "$T/active"; cp "$T/active" "$T/current"
	run ios-hyper-setup.sh --restore; check "restore the inactive slot" eval '[ $? = 0 ] && cmp -s "$T/boot_m.bak" "$BN/boot_$M"'
	cp "$BN/boot_$M" "$T/restored.bak"
	{ printf 'ANDROID!'; head -c 9000000 /dev/urandom; } > "$BN/boot_$M"; truncate -s 96M "$BN/boot_$M"
	refused "restore refuses a changed inactive boot" "changed outside ios-hyper" ios-hyper-setup.sh --restore
	cp "$T/restored.bak" "$BN/boot_$M"
	refused "switch after restore" "does not hold the boot menu" ios-hyper-switch.sh --no-reboot
	run ios-hyper-setup.sh "$T/fairlady.img" "$digest"; check "install again" [ $? = 0 ]
	B=$T/phone/data/adb/ios-hyper/stock
	cp "$B/SHA256SUMS" "$T/sums.bak"
	awk -v name="boot_$M.img" -v hash="0000000000000000000000000000000000000000000000000000000000000000" \
		'$2 == name {print hash "  " name; next} {print}' "$B/SHA256SUMS" > "$B/SHA256SUMS.new"
	mv "$B/SHA256SUMS.new" "$B/SHA256SUMS"
	refused "a backup that differs from its record is refused" "saved boot_$M failed verification" ios-hyper-setup.sh --restore
	cp "$T/sums.bak" "$B/SHA256SUMS"
	mv "$B/SHA256SUMS" "$T/sums.bak"
	refused "a backup without a digest record is refused" "saved boot_$M failed verification" ios-hyper-setup.sh --restore
	mv "$T/sums.bak" "$B/SHA256SUMS"
	# An interrupted write leaves the first part of our image and later
	# partial or original bytes. The write marker plus the verified original
	# makes restore possible without treating an unrelated boot as ours.
	saved=$(awk -v name="boot_$M.img" '$2 == name {print $1}' "$B/SHA256SUMS")
	printf '%s %s %s\n' "$(menu_sum "$T/fairlady.img")" "$(first4k "$T/fairlady.img")" "$saved" \
		> "$B/.installing_boot_$M"
	cp "$T/boot_m.bak" "$BN/boot_$M"
	dd if="$T/fairlady.img" of="$BN/boot_$M" bs=1M count=1 conv=notrunc 2>/dev/null
	run ios-hyper-setup.sh --restore; check "restore recovers a partial menu write" eval '[ $? = 0 ] && cmp -s "$T/boot_m.bak" "$BN/boot_$M"'
	check "the interrupted marker and menu record are removed" eval '[ ! -e "$B/.installing_boot_$M" ] && [ ! -e "$B/menu_$M.sha256" ]'
	printf '%s %s %s\n' "$(menu_sum "$T/fairlady.img")" "$(first4k "$T/fairlady.img")" "$saved" \
		> "$B/.installing_boot_$M"
	cp "$T/boot_m.bak" "$BN/boot_$M"
	dd if="$T/fairlady.img" of="$BN/boot_$M" bs=1 count=4 conv=notrunc 2>/dev/null
	run ios-hyper-setup.sh --restore; check "restore recovers a boot with an interrupted header" eval '[ $? = 0 ] && cmp -s "$T/boot_m.bak" "$BN/boot_$M"'
	run ios-hyper-setup.sh "$T/fairlady.img" "$digest"; check "install after a partial-write recovery" [ $? = 0 ]
	printf '%s %s %s\n' "$(menu_sum "$T/fairlady.img")" "$(first4k "$T/fairlady.img")" "$saved" \
		> "$B/.installing_boot_$M"
	{ printf 'ANDROID!'; head -c 9000000 /dev/urandom; } > "$BN/boot_$M"; truncate -s 96M "$BN/boot_$M"
	refused "restore refuses another boot under a stale write marker" "changed outside ios-hyper" ios-hyper-setup.sh --restore
	rm -f "$B/.installing_boot_$M"
	cp "$T/menu.img.save" "$BN/boot_$M"
	cp "$BN/boot_$M" "$T/menu.bak"
	{ printf 'ANDROID!'; head -c 9000000 /dev/urandom; } > "$BN/boot_$M"; truncate -s 96M "$BN/boot_$M"
	refused "boot changed outside ios-hyper" "changed outside ios-hyper" ios-hyper-setup.sh --check "$T/fairlady.img" "$digest"
	cp "$T/menu.bak" "$BN/boot_$M"
	cp "$T/fairlady.img" "$BN/boot_$H"
	refused "the menu in ColorOS's own slot" "holds the boot menu" ios-hyper-setup.sh --check "$T/fairlady.img" "$digest"
	cp "$T/boot_h.bak" "$BN/boot_$H"
	if [ "$M" = a ]; then
		run ios-hyper-setup.sh "$T/fairlady-old.img" "$old_digest"
		check "an image with autoboot=boot_a still works in slot a" [ $? = 0 ]
		check "the old menu is in boot_a" cmp -s "$T/fairlady-old.img" "$BN/boot_a"
	else
		refused "an image with autoboot=boot_a cannot use slot b" "does not include boot_b" \
			ios-hyper-setup.sh "$T/fairlady-old.img" "$old_digest"
	fi
done
unset IOS_HYPER_TEST_STOCK_C25

[ $bad = 0 ] && echo "slot-test.sh: all good"
exit $bad

# OnePlus 15T · build and recovery

[简体中文](fairlady.zh.md) · [Device configuration](../arch/arm64/boot/dts/fairlady/) · [Support status](../README.md)

This guide covers the PLZ110 only. It uses the same [ios-hyper build](../ios-hyper-build.sh) as the Xiaomi boards. Firmware, an IPSW, extracted files and generated identities stay local.

## What was tested

A Chinese-market PLZ110, project 25821, 16 GB RAM, 512 GB storage, ColorOS 17.0.2.301 CN01 (`PLZ110_11.C.25_1250_202612042338`). ColorOS runs from B. A already had a different complete firmware set and was marked unbootable before the port. The menu replaces only `boot_a`. No automatic slot service is installed.

The phone brought up eight cores and native UFS, restored Data after a restart, opened Settings, returned Home and booted back into ColorOS. Both 128 GB and 256 GB installations passed the System readback with `--compare`. A clean build from public source booted on a fresh 256 GB DSU and Settings reported 256 GB. The stock `boot_a` restore command has only been tested on the host.

## Host setup

Use an Apple Silicon Mac with Xcode selected, a path without spaces, and ample free space. Budget about 100 GB for a first build, including local inputs and temporary files. The development machine used macOS 27.3, Xcode 27.3, Python 3.15 and a separate Python 3.14 for Mu. Linux and the Windows assistant target the Xiaomi build.

Install Android platform-tools and [rustup](https://rustup.rs/). Example Homebrew packages include [ipsw](https://formulae.brew.sh/formula/ipsw), [ldid](https://formulae.brew.sh/formula/ldid) and [7-Zip](https://formulae.brew.sh/formula/sevenzip).

```sh
git clone https://github.com/redemption2077/ios-color.git
cd ios-color
brew install python@3.15 python@3.14 bison gawk pkgconf zstd xz ipsw ldid sevenzip
export PATH="$(brew --prefix bison)/bin:$PATH"
xcrun --sdk iphoneos --show-sdk-path

python3.15 -m venv .venv
.venv/bin/python3 -m pip install -r tools/ios-hyper/fairlady/requirements.txt
python3.14 -m venv .tools/edk
.tools/edk/bin/python3 -m pip install edk2-pytool-extensions==0.31.8 edk2-pytool-library==0.23.18
rustup toolchain install 1.99.1 --profile minimal --target aarch64-apple-ios
rustup toolchain install nightly-2026-12-25 --profile minimal --component rust-src
```

The Darwin libraries also need `iPhoneOS16.5.sdk` from [theos/sdks](https://github.com/theos/sdks/tree/104bd6cc8924fcdef1cd9de0bd59d27b9272defb/iPhoneOS16.5.sdk). Set `THEOS` to a directory containing `sdks/iPhoneOS16.5.sdk`. The default is `.tools/theos` inside the repository. Keep the SDK out of Git.

## Build without writing to the phone

Use the iPhone 11 (`iPhone12,1`) iOS 27.0 IPSW for 24A437. The build checks its digest, verifies the three restore volumes and mounts them read-only. Connect one phone with USB debugging enabled and root already granted to the ADB shell. On ColorOS B, **turn on Wi-Fi** and run the pull once into a new directory.

```sh
export BOARD=fairlady
export WORK="$PWD/build/ios-hyper/fairlady"
export PHONE_PULL="$WORK/coloros"
export IPSW="$HOME/Downloads/iPhone12,1_27.0_24A437_Restore.ipsw"
bash tools/ios-hyper/phone/pull-phone.sh "$PHONE_PULL"
ONLY=check bash ios-hyper-build.sh
bash ios-hyper-build.sh
(cd "$WORK/out" && shasum -a 256 -c SHA256SUMS)
```

After the pull, no connected phone is needed for builds. Keep the exports in your shell or in the ignored `ios-hyper.conf`. Use a fresh `WORK` for a different board. The build fetches pinned dependencies, generates the board tables and builds Mu, XNU, libraries, the system image and the menu. The two output images are a matched pair. Keep the identity under `private/PLZ110/config/` across updates.

Before pulling, enable Bluetooth once and check that ColorOS has the correct date and time. The pull reads the factory radio calibration, controller addresses and PMIC clock offset. Pairing keys stay in ColorOS. Firmware, calibration, generated images and device logs are private. Keep them off GitHub.

Older pulls without `wlan0.permanent` or `bluetooth.controller` leave the corresponding radio off. To upgrade, set `PHONE_PULL` to a new directory and repeat the pull and build above. To boot without Bluetooth, rebuild the menu with `FAIRLADY_BT=0 ONLY=boot bash ios-hyper-build.sh`. The Wi-Fi driver can start on its own.

| Change | Rebuild |
| --- | --- |
| Menu or loader | `STEP=loader bash ios-hyper-build.sh` |
| UEFI | `STEP=uefi bash ios-hyper-build.sh` |
| Kernel or board table | `ONLY=kernel bash ios-hyper-build.sh` followed by `STEP=loader bash ios-hyper-build.sh` |
| Boot arguments only | `ONLY=boot bash ios-hyper-build.sh` |
| System resources or launch jobs | `STEP=small bash ios-hyper-build.sh` |
| Injected libraries or graphics | `STEP=libraries bash ios-hyper-build.sh` |

These shortcuts assume a completed build and the same inputs. `ONLY` runs exactly one stage. `STEP` runs from that stage to the end. The default follows upstream's first-boot pruning. The optional `ALLOW=purplebuddy` keeps Setup Assistant when rebuilding from `small`. This variant has only been built offline.

After building, unmount the read-only images in reverse order. Run `ONLY=unpack bash ios-hyper-build.sh` to mount them again before rebuilding userland.

```sh
hdiutil detach "$WORK/ios27/cryptex/app"
hdiutil detach "$WORK/ios27/cryptex/os"
hdiutil detach "$WORK/ios27/rootfs"
```

## Before installation

> [!WARNING]
> The following operations can prevent booting and can cause data loss. Read [Security](../SECURITY.md), back up personal data, both slots' critical partitions and partition tables off-device, and verify the backups. Make sure you can enter bootloader fastboot and recover B without Android. Keep external power available. Battery telemetry is incomplete under iOS.

Check the bootloader is unlocked, ColorOS B is active and marked successful, and there is no pending OTA or merge. The [installer](../tools/ios-hyper/phone/ios-hyper-setup.sh) checks specific stock boot digests. A matching model alone is insufficient. Stop on a mismatch. Do not cross-flash another phone's firmware or change the checks to force an install.

Before the **first** installation, compare both original boot partitions with the allowed digests in the setup script, before allocating any space. The test phone used a stock boot image with root provided separately. An existing menu changes A's digest, so use the saved, verified original for subsequent checks.

```sh
adb exec-out su -c 'sha256sum /dev/block/by-name/boot_a /dev/block/by-name/boot_b'
grep -E 'stock_a=|boot_b.*= [[:xdigit:]]{64}' tools/ios-hyper/phone/ios-hyper-setup.sh
```

### 1. Allocate storage once

Choose 128 or 256 GB of Android free space. Allow another 1 GiB for the auxiliary image, one temporary copy of System and a 16 GiB reserve. Android allocates the DSU under `/data/gsi/dsu/ioshyper` without repartitioning GPT or `super`. Keep it disabled in Android.

```sh
PHONE=tools/ios-hyper/phone
OUT="$WORK/out"
GB=256  # or 128
IOS_HYPER_CHECK_ONLY=1 bash "$PHONE/install-system.sh" "$OUT/system27.apfs" "$GB"
```

The next command **creates and populates the DSU**. Skip it on an existing installation. The comparison that follows checks the content on storage.

```sh
bash "$PHONE/install-system.sh" "$OUT/system27.apfs" "$GB"
python3 "$PHONE/update-system.py" "$OUT/system27.apfs" --compare
```

### 2. Stage and check the menu

These commands copy files to Android's temporary directory and run preflight checks. They leave the boot partition untouched.

```sh
(cd "$OUT" && shasum -a 256 -c SHA256SUMS)
HASH=$(awk '$2 == "boot_a-avb.img" {print $1}' "$OUT/SHA256SUMS")
adb push "$PHONE/ios-hyper-setup.sh" "$PHONE/ios-hyper-switch.sh" "$OUT/boot_a-avb.img" /data/local/tmp/
adb shell "su -c 'cd /data/local/tmp && sh ios-hyper-setup.sh --check boot_a-avb.img $HASH'"
```

The next command **backs up and replaces inactive `boot_a`** and reads it back. B stays active. The local stock backup on Android is `/data/adb/ios-hyper/stock/boot_a.img`. Keep your independent off-device copy.

```sh
adb shell "su -c 'cd /data/local/tmp && sh ios-hyper-setup.sh boot_a-avb.img $HASH'"
```

### 3. Start iOS

This command **selects A and restarts**. Use volume down to highlight iOS and press Power once. ColorOS is the first item. Choosing it returns to B. To enter iOS again from ColorOS, run the switch command again.

```sh
adb shell "su -c 'sh /data/local/tmp/ios-hyper-switch.sh'"
```

## Updates and recovery

- **Boot-only change.** Repeat steps 2 and 3. Keep the installed DSU.
- **System change.** In ColorOS B, run `python3 "$PHONE/update-system.py" "$OUT/system27.apfs"` to inspect the plan. Add `--write` only when ready to replace System. Verify with `--compare`. Keep Data starting at block 2,042,368 (4 KiB blocks). The updater reads the current extent list each time. Install the matching menu if its kernel, libraries or job list changed.
- **Normal return.** Hold five fingers on the display together for about two seconds. When the menu reappears, select ColorOS. The kernel saves Data and logs on orderly return.
- **Failed boot.** If the menu is reachable, choose ColorOS. Otherwise use the hardware keys to enter bootloader fastboot. On the verified unit, hold Power and Volume Up until it vibrates, release, then hold both volume keys and Power with USB disconnected. Reconnect after fastboot appears. Check the device, `fastboot getvar slot-successful:b` and `fastboot getvar slot-unbootable:b`. Only for the expected device with a healthy B, `fastboot set_active b` followed by `fastboot reboot` returns it to ColorOS.
- **Remove the menu.** In ColorOS B, stage the current setup script. Run `adb shell "su -c 'sh /data/local/tmp/ios-hyper-setup.sh --check --restore'"` first. Removing `--check` restores just the saved stock `boot_a` and verifies it. The original A may still be unbootable. Leave B active. This operation keeps the DSU.
- **Remove iOS storage.** Only after verifying the active DSU is `ioshyper` and saving everything you need, the Android command `gsi_tool wipe` as root deletes that DSU, **including all iOS Data**. A wipe is never an update step.

## Implementation notes

The PLZ110 BootShim preserves the ABL FDT. The [PEI handoff](../uefi/fairlady/XblProtocols.c) validates XBL's Kernel reservation before placing XNUP at `0xc8000000`. The Xiaomi load address lies outside this phone's usable RAM. The SM8850 platform setup keeps the display's SMMU streams and releases the old UFS mapping. The loader publishes the secondary CPU entry for all eight cores. The native arm64e configuration uses a 43-bit user address space and the original dyld cache.

The [board notes](../arch/arm64/boot/dts/fairlady/README.md) and [source credits](../NOTICE.md) cover the hardware. The earlier single-core USB/RAM experiments are archived separately. Their images, timing limits and storage assumptions do not apply to this workflow.

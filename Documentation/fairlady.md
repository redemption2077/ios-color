# OnePlus 15T · build and recovery

[简体中文](fairlady.zh.md) · [Device configuration](../arch/arm64/boot/dts/fairlady/) · [Support status](../README.md)

This guide covers the PLZ110 only. It uses the same [ios-hyper build](../ios-hyper-build.sh) as the Xiaomi boards. Firmware, an IPSW, extracted files and generated identities stay local.

## What was tested

A Chinese-market PLZ110, project 25821, 16 GB RAM, 512 GB storage, ColorOS 17.0.2.301 CN01 (`PLZ110_11.C.25_1250_202612042338`). ColorOS runs from B. A already had a different complete firmware set and was marked unbootable before the port. The menu replaces only `boot_a`. No automatic slot service is installed. The build and installer require C.25, but accept ColorOS in either slot; the menu goes into the inactive one. Only C.25 with ColorOS in B has been tested on hardware.

The phone brought up eight cores and native UFS, restored Data after a restart, opened Settings, returned Home and booted back into ColorOS. Both 128 GB and 256 GB installations passed the System readback with `--compare`. A clean build from public source booted on a fresh 256 GB DSU and Settings reported 256 GB. The boot restore operation has only been tested on the host.

## Host setup

The build runs on an Apple Silicon Mac with Xcode, on Linux, or on Windows through WSL 2. Linux and WSL use Theos' cctools ld64 and LLVM instead of Xcode; the phone steps and the resulting images are the same. Keep the repository path free of spaces and budget about 100 GB for a first build, including the IPSW and temporary files. Linux validation used Ubuntu 26.04 arm64 and x86_64; on x86_64 the final BootShim and boot-image packaging were rebuilt, while a full clean x86_64 build and the WSL 2 route have not yet been run from scratch. The Windows assistant targets the Xiaomi boards.

### macOS

The verified macOS host uses macOS 27.3, Xcode 27.3, Python 3.15 and a separate Python 3.14 for Mu. Linux builds use Ubuntu's Python venv instead; Python 3.12 or newer is enough for the fairlady tools.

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

### Linux and Windows WSL 2

Use Ubuntu 26.04 or newer, either natively or in **WSL 2** (x86_64 and arm64 are supported). On Windows, keep the checkout and all build output inside Ubuntu's filesystem, such as `~/ios-color`, not under `/mnt/c`. The host setup changes nothing on the phone.

```sh
git clone https://github.com/redemption2077/ios-color.git
cd ios-color
bash tools/ios-hyper/fairlady/prepare-linux.sh --check
bash tools/ios-hyper/fairlady/prepare-linux.sh --install
export PATH="$HOME/.cargo/bin:$HOME/.local/bin:$PATH"
```

The script installs the Ubuntu packages, Theos' Linux toolchain and `iPhoneOS16.5.sdk` under `.tools/theos`, Rust 1.99.1 with `aarch64-apple-ios`, Rust `nightly-2026-12-25` with `rust-src`, the Python environments, `ipsw` and `rcodesign`. LLVM 21 supplies clang and the Mach-O binary utilities; Theos supplies the cctools ld64 used to link native arm64e code. `rcodesign` signs the Control Center bundle because Xcode's `codesign` is not available there. `--check` only reports what is missing.

The final BootShim step uses the compiler selected by `host.sh` (Xcode's clang on macOS, LLVM on Linux/WSL) and zig's lld on both. It does not call `xcrun` on Linux.

Windows' WSL 2 needs a way to reach the phone over USB. Either attach it to WSL with [usbipd-win](https://github.com/dorssel/usbipd-win) and install Linux `adb`/`fastboot`, or call the Windows `adb.exe` from WSL through a wrapper on `PATH`. The phone scripts use `adb` and must not be run as root inside Ubuntu.

## Build without writing to the phone

Use the iPhone 11 (`iPhone12,1`) iOS 27.0 IPSW for 24A437. The build checks its digest and the three restore volumes. macOS mounts them read-only; Linux/WSL uses the shared 7-Zip path. Connect one phone with USB debugging enabled and root already granted to the ADB shell. On ColorOS C.25 (either active slot), **turn on Wi-Fi** and run the pull once into a new directory.

```sh
export BOARD=fairlady
export WORK="$PWD/build/ios-hyper/fairlady"
export PHONE_PULL="$WORK/coloros"
export IPSW="$HOME/Downloads/iPhone12,1_27.0_24A437_Restore.ipsw"
bash tools/ios-hyper/phone/pull-phone.sh "$PHONE_PULL"
ONLY=check bash ios-hyper-build.sh
bash ios-hyper-build.sh
(cd "$WORK/out" && shasum -a 256 -c SHA256SUMS)           # macOS
(cd "$WORK/out" && sha256sum -c SHA256SUMS)              # Linux/WSL
```

After the pull, no connected phone is needed for builds. Keep the exports in your shell or in the ignored `ios-hyper.conf`. Use a fresh `WORK` for a different phone. The build fetches pinned dependencies, generates the board tables and builds Mu, XNU, libraries, the system image and the menu. The two output images are a matched pair. Each `WORK` keeps its identity seed under `$WORK/hakios/identity/fairlady`; a new or empty `WORK` never inherits the legacy seed in `private/PLZ110/config/`. If an older `WORK`'s existing boot image already contains that seed's `identity=` argument, the seed is copied into that `WORK` once. Set `XDG_CONFIG_HOME` explicitly to adopt a particular seed for another directory. Keep each seed across updates and never share one identity between two phones.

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

On macOS, unmount the read-only images in reverse order after building. Run `ONLY=unpack bash ios-hyper-build.sh` to mount them again before rebuilding userland.

```sh
hdiutil detach "$WORK/ios27/cryptex/app"
hdiutil detach "$WORK/ios27/cryptex/os"
hdiutil detach "$WORK/ios27/rootfs"
```

Linux and WSL use the shared 7-Zip unpacker and leave no disk images mounted. To unpack again there, remove `$WORK/ios27` and run `ONLY=unpack bash ios-hyper-build.sh`.

## Before installation

> [!WARNING]
> The following operations can prevent booting and can cause data loss. Read [Security](../SECURITY.md), back up personal data, both slots' critical partitions and partition tables off-device, and verify the backups. Make sure you can enter bootloader fastboot and recover ColorOS's slot without Android. Keep external power available. Battery telemetry is incomplete under iOS.

Check the bootloader is unlocked and ColorOS C.25 is active in slot A or B, healthy, marked successful, and has no pending OTA or merge. The [installer](../tools/ios-hyper/phone/ios-hyper-setup.sh) checks the PLZ110 model and project, the running C.25 build, the stock C.25 boot digest of the active slot, the inactive slot's boot and low-level boot chain before backing the boot up, saved backups on later installs, the image label and size, and the disabled DSU. A matching model alone is insufficient. Stop on a mismatch. Do not cross-flash another phone's firmware or change the checks to force an install.

Before the **first** installation, the preflight reads the active slot's boot and the inactive slot's chain without allocating any space. Both `install-system.sh`'s check-only mode and `update-system.py --check-install` run `ios-hyper-setup.sh --check-boot` before creating a DSU. The active slot must be C.25. The inactive slot may have a different, older firmware set; its `xbl`, `xbl_config`, `abl`, `tz`, `hyp`, `aop`, `aop_config`, `devcfg`, `keymaster`, `qupfw`, `cpucp`, `cpucp_dtb`, `shrm`, `uefi`, `uefisecapp`, `featenabler` and related A/B chain partitions must all be present, equally sized, non-empty and consistent. XBL, XBL_CONFIG, ABL and UEFI must have valid 64-bit ELF headers. A missing, zeroed or corrupt target chain stops before any write. A complete but different chain is accepted as an older/unverified firmware set and is not copied or replaced; this is not proof that an arbitrary firmware version will boot. The test phone had C.25 in B and the previous firmware in A.

```sh
adb push tools/ios-hyper/phone/ios-hyper-setup.sh /data/local/tmp/
adb shell "su -c 'sh /data/local/tmp/ios-hyper-setup.sh --check-boot'"
```

The first install backs up the inactive boot before replacing only that partition. An existing menu changes the inactive slot's digest, so use the saved, verified original for subsequent checks.

```sh
adb exec-out su -c 'sha256sum /dev/block/by-name/boot_a /dev/block/by-name/boot_b'
grep -E 'stock_c25=' tools/ios-hyper/phone/ios-hyper-setup.sh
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
(cd "$OUT" && shasum -a 256 -c SHA256SUMS)               # macOS
(cd "$OUT" && sha256sum -c SHA256SUMS)                   # Linux/WSL
HASH=$(awk '$2 == "boot-avb.img" {print $1}' "$OUT/SHA256SUMS")
adb push "$PHONE/ios-hyper-setup.sh" "$PHONE/ios-hyper-switch.sh" "$OUT/boot-avb.img" /data/local/tmp/
adb shell "su -c 'cd /data/local/tmp && sh ios-hyper-setup.sh --check boot-avb.img $HASH'"
```

The setup also checks that the image's loader searches the slot it will be written to. An older image that searches only `boot_a` is refused when the target is `boot_b`; rebuild the menu with the current build script.

After a full readback, the installer records a digest of the menu's immutable content (the first 92 MiB and the final 4 KiB containing the AVB footer) in `menu_<slot>.sha256`; the menu's own mutable log and wish range is excluded. Switching requires this completion record, so a power loss or an interrupted `dd` cannot leave a partial menu activatable. Reinstall the menu with the current setup after upgrading from an older installer that has no record.

The next command **backs up and replaces the inactive boot partition** (`boot_a` when ColorOS runs from B, `boot_b` when it runs from A) and reads it back. ColorOS's slot stays active. The local stock backup on Android is `/data/adb/ios-hyper/stock/boot_<slot>.img`, with its digest in `SHA256SUMS`. Keep your independent off-device copy.

```sh
adb shell "su -c 'cd /data/local/tmp && sh ios-hyper-setup.sh boot-avb.img $HASH'"
```

### 3. Start iOS

This command **selects the menu's slot and restarts** (the slot ColorOS does not run from). Immediately before changing the slot it runs the installer copy recorded during installation with `--check-switch`, rechecking the active C.25 slot, the inactive boot chain and the menu completion record. Use volume down to highlight iOS and press Power once. ColorOS is the first item. Choosing it returns to the slot ColorOS ran from. To enter iOS again from ColorOS, run the switch command again.

```sh
adb shell "su -c 'sh /data/local/tmp/ios-hyper-switch.sh'"
```

## Updates and recovery

- **Boot-only change.** Repeat steps 2 and 3. Keep the installed DSU.
- **System change.** In the running ColorOS, run `python3 "$PHONE/update-system.py" "$OUT/system27.apfs"` to inspect the plan. Add `--write` only when ready to replace System. Verify with `--compare`. Keep Data starting at block 2,042,368 (4 KiB blocks). The updater reads the current extent list each time. Install the matching menu if its kernel, libraries or job list changed.
- **Normal return.** Hold five fingers on the display together for about two seconds. When the menu reappears, select ColorOS. The kernel saves Data and logs on orderly return.
- **Failed boot.** If the menu is reachable, choose ColorOS. Otherwise use the hardware keys to enter bootloader fastboot. On the verified unit, hold Power and Volume Up until it vibrates, release, then hold both volume keys and Power with USB disconnected. Reconnect after fastboot appears. Let `H` be the slot ColorOS ran from before the menu (`H=b` on the test phone, `H=a` when ColorOS was in A). Check the device, `fastboot getvar slot-successful:$H` and `fastboot getvar slot-unbootable:$H`. Only for the expected device with a healthy ColorOS slot, `fastboot set_active $H` followed by `fastboot reboot` returns it to ColorOS.
- **Remove the menu.** In the running ColorOS, stage the current setup script. Run `adb shell "su -c 'sh /data/local/tmp/ios-hyper-setup.sh --check --restore'"` first. Removing `--check` restores the saved original boot of the inactive slot and verifies it. A menu slot without a saved original is refused; recover with your independent backup. After an interrupted write, a marker records the image's first 4 KiB and the verified original so restore can recover the partial menu; a different boot or a stale marker is refused. The restored slot may still be unbootable. Leave ColorOS active. This operation keeps the DSU.
- **Remove iOS storage.** Only after verifying the active DSU is `ioshyper` and saving everything you need, the Android command `gsi_tool wipe` as root deletes that DSU, **including all iOS Data**. A wipe is never an update step.

## Implementation notes

The PLZ110 BootShim preserves the ABL FDT. The [PEI handoff](../uefi/fairlady/XblProtocols.c) validates XBL's Kernel reservation before placing XNUP at `0xc8000000`. The Xiaomi load address lies outside this phone's usable RAM. The SM8850 platform setup keeps the display's SMMU streams and releases the old UFS mapping. The loader publishes the secondary CPU entry for all eight cores. The native arm64e configuration uses a 43-bit user address space and the original dyld cache.

The [board notes](../arch/arm64/boot/dts/fairlady/README.md) and [source credits](../NOTICE.md) cover the hardware. The earlier single-core USB/RAM experiments are archived separately. Their images, timing limits and storage assumptions do not apply to this workflow.

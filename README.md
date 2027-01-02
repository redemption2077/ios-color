<p align="center">
  <a href="Documentation/assets/fairlady-settings.webp">
    <picture>
      <source media="(prefers-color-scheme: dark)" srcset="Documentation/assets/ios-color-dark.webp">
      <img src="Documentation/assets/ios-color-light.webp" alt="ios-color · iOS 27 Settings running on a OnePlus 15T" width="100%">
    </picture>
  </a>
</p>

<p align="center">
  <a href="README.zh.md">简体中文</a> &nbsp;·&nbsp;
  <a href="Documentation/fairlady.md"><strong>Build guide</strong></a> &nbsp;·&nbsp;
  <a href="arch/arm64/boot/dts/fairlady/">Hardware</a> &nbsp;·&nbsp;
  <a href="https://github.com/redemption2077/ios-color/issues/new?template=bug.yml">Issues</a>
</p>

**ios-color** adds the **OnePlus 15T** (`fairlady`) to [ios-hyper](https://github.com/melvincarroz/ios-hyper). Choose iOS 27 or ColorOS from the slot A boot menu. iOS starts from internal storage without a computer and keeps your data across restarts.

## On the OnePlus 15T

PLZ110 (China) · 16 GB / 512 GB · ColorOS 17.0.2.301 CN01 · [Device photo](Documentation/assets/fairlady-settings.webp)

| Area | Verified on C.25 |
| --- | --- |
| Boot | Mu UEFI menu on slot A, ColorOS on B. All eight CPU cores online. |
| Storage | Native UFS, 128 or 256 GB Android DSU, APFS System and persistent Data. |
| Display | AA616 at 120 Hz with direct scanout. Adjust brightness in Control Center. |
| Graphics | Adreno 840 v2, Turnip and Metal translation. The GPU scales from 222 to 726 MHz under load. |
| Input | S3910 multitouch, tap to wake, power and volume keys, the left Action Button and haptic feedback. |
| Wi-Fi | 2.4 and 5 GHz, including 160 MHz on channel 44. Scans work while connected. Wi-Fi stays connected through lock and wake and rejoins a saved network after hotspot loss. |
| Bluetooth | AirPods Pro paired and played audio over the Brahma controller. |
| Battery | The NFG8011B reports charge level, current, voltage and temperature. The charging indicator responds to USB plug and unplug events. |
| Flashlight | The PMH0101 flash LED can be switched from Control Center. |

**Known issues** · Large clock digits can show fine streaks. The Action Button settings page has no body model. The button works. The phone enumerates as an Apple iPhone over USB, but host data services (Finder, Xcode) are not yet usable. Battery readings still need testing across a full discharge.

**Still missing** · Always-on display, built-in audio, cellular, cameras and other sensors.

## Build from source

> [!WARNING]
> This port is experimental. Installation changes boot storage. Verify your backups and [recovery steps](Documentation/fairlady.md#updates-and-recovery) first. Keep sensitive data and personal accounts off this device. [Security notes](SECURITY.md)

Start with the **[OnePlus 15T guide](Documentation/fairlady.md)** for host setup, firmware checks, installation and data-preserving updates. You need an Apple Silicon Mac with Xcode, or Ubuntu 26.04 (including Windows WSL 2), the iPhone12,1 IPSW for 24A437 and an unlocked, rooted PLZ110 running ColorOS C.25 in slot A or B. The menu is written to the inactive slot; only C.25 with ColorOS in B has been tested on hardware.

```sh
export BOARD=fairlady
export IPSW="$HOME/Downloads/iPhone12,1_27.0_24A437_Restore.ipsw"
export PHONE_PULL="$PWD/build/ios-hyper/fairlady/coloros"

bash tools/ios-hyper/phone/pull-phone.sh "$PHONE_PULL"  # once per firmware version
bash ios-hyper-build.sh
```

These commands read the phone's files and build locally. The output directory `build/ios-hyper/fairlady/out/` contains `boot-avb.img`, `system27.apfs` and `SHA256SUMS`. Keep your images and firmware private. Xiaomi owners should follow the [upstream guide](https://github.com/melvincarroz/ios-hyper#start-here).

## Contributing

The port shares the SM8850 drivers and build pipeline with the Xiaomi 17 Pro and Pro Max. Start with the [board notes](arch/arm64/boot/dts/fairlady/README.md) and [contribution guide](CONTRIBUTING.md). Device reports are most useful with the exact firmware, commit and steps to reproduce.

Built on [ios-hyper](https://github.com/melvincarroz/ios-hyper), HakiOS, UniXNU, Project Silicium and the work of the OnePlus kernel community. [Credits and licences](NOTICE.md)

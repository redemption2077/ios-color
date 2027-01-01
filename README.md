# ios-hyper · OnePlus 15T

English · [简体中文](README.zh.md)

Run **iOS 27 alongside ColorOS** on the OnePlus 15T (`fairlady`, PLZ110). This fork adds a third SM8850 device to [melvincarroz/ios-hyper](https://github.com/melvincarroz/ios-hyper), alongside the Xiaomi 17 Pro and 17 Pro Max. It uses the same boot menu, XNU kernel, graphics stack and APFS image builder.

**The 15T boots to the Home Screen.** A physical PLZ110 started iOS from its own storage, opened Settings and returned Home with a swipe. The boot menu also brought the phone back to ColorOS. After installation, neither a computer nor a USB transfer is needed to start iOS from the menu.

[Build and recovery guide](Documentation/fairlady.md) · [Board package](arch/arm64/boot/dts/fairlady/) · [Report a problem](https://github.com/redemption2077/ios-hyper/issues/new?template=bug.yml)

## Device support

Tested on a **16 GB / 512 GB** Chinese-market unit with ColorOS 17.0.2.301 CN01 (C.25), an AA616 panel and Adreno 840 v2. The system image comes from iPhone12,1 build 24A437.

| Area | On the 15T |
| --- | --- |
| Boot and storage | Mu UEFI menu on A, ColorOS on B. Eight CPU cores, native UFS, a 128 GB Android DSU with APFS System and persistent Data. |
| Graphics | Turnip and Metal translation, GPU composition, lock screen and SpringBoard. The current profile requests 60 Hz and caps GPU votes at 422 MHz. |
| Input | S3910 multitouch, Home gesture, tap to wake, power and volume buttons. |
| In progress | Brightness control, 120 Hz, always-on display, GPU power management, haptics and the side action button. |
| Unavailable | Wi-Fi, Bluetooth and a reliable battery reading. Audio, cellular, cameras and the remaining sensors still need board work. |

The Xiaomi feature list and installation instructions apply to those devices. See the [upstream project](https://github.com/melvincarroz/ios-hyper) for their status.

## Build

For developers with an Apple Silicon Mac, Xcode, a matching IPSW and a rooted, unlocked PLZ110. Follow the [host setup and input checks](Documentation/fairlady.md) first. Run these commands from the repository root while ColorOS is running from B.

```sh
export BOARD=fairlady
export IPSW="$HOME/Downloads/iPhone12,1_27.0_24A437_Restore.ipsw"
export PHONE_PULL="$PWD/build/ios-hyper/fairlady/coloros"
bash tools/ios-hyper/phone/pull-phone.sh "$PHONE_PULL"  # once per firmware version
bash ios-hyper-build.sh
```

The build produces `boot_a-avb.img`, `system27.apfs` and `SHA256SUMS` in `build/ios-hyper/fairlady/out/`. These files contain material from your device and IPSW. Keep them private.

> [!WARNING]
> This is an experimental source port. Installation changes boot storage and can leave the phone unable to start. Check both slots, verify your backups and know how to get back to ColorOS before writing anything. The 15T installer supports a narrow C.25 slot layout. Do not use the Xiaomi installer or copy firmware between slots.
>
> Treat credentials and files in iOS as exposed to anyone with access to the device. Avoid personal accounts, payment apps and sensitive data. See [Security](SECURITY.md).

## Development

Start with the [15T integration notes](Documentation/fairlady.md) and [contribution guide](CONTRIBUTING.md). The earlier USB experiments are archived. All current device work goes through `BOARD=fairlady` in [ios-hyper-build.sh](ios-hyper-build.sh).

Thanks to [ios-hyper](https://github.com/melvincarroz/ios-hyper), HakiOS, the UniXNU community, Project Silicium and the OnePlus kernel developers. [Notices and licences](NOTICE.md) cover the source components and their authors. This repository distributes source only.

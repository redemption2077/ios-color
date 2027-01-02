# OnePlus 15T (`fairlady`)

| Property | Verified configuration |
| --- | --- |
| Hardware | PLZ110, project 25821, SM8850, 16 GB / 512 GB |
| Android | ColorOS 17.0.2.301 CN01, C.25, Android product `OP64DDL1`, DT index 8, overlay 4 |
| Display | 1216 × 2640 AA616 P-7-A0020, 4864-byte stride, 120 Hz scanout |
| Input | Synaptics S3910 on QUP4 SPI19. PON RESIN is volume up, PMH0101 GPIO6 is volume down. TLMM 97 is the Action Button. |
| GPU | Adreno 840 v2, KGSL chip ID `0x44050a01`, 222–726 MHz |
| Wi-Fi | Peach on PCIe 0, HTT 3.149, C.25 ODM board file and regulatory data |
| Bluetooth | WCN786x Brahma 2.0, QUP3 SE5 (SE18), 8 Mbaud, PMH0104 GPIO5 enable |
| Power | NFG8011B fuel gauge on SE13, USBIN observer, PMK8850 RTC on SPMI 0 |
| Build | `BOARD=fairlady bash ios-hyper-build.sh` · [device guide](../../../../../Documentation/fairlady.md) |

[board.dts](board.dts) and [soc.dtsi](soc.dtsi) feed [the shared board generator](../../../../../tools/boards.py). The Android vendor DTB, ABL's live FDT and the device tree passed to XNU each serve a different purpose. The host checks the C.25 files. PEI checks the actual memory map, KGSL configuration, TSENS and touch wiring on each boot.

The `boot` node gives generic bench tools conservative defaults. The installed image uses [fairlady.config](../../../configs/kconfig/fairlady.config) and the GPU and display defaults in [pe_bootargs.c](../../../../../kernel/patches/0002-platform-arm64.patch). The build adds device options in `step_boot` in [ios-hyper-build.sh](../../../../../ios-hyper-build.sh).

## Shared hardware and board differences

- [Mu](../../../../../uefi/board-pkg.py) derives the OnePlus package from the same SM8850 package as the other boards. PLZ110 keeps the display mappings across UEFI initialization and releases the old UFS mapping. XNUP resides inside the XBL Kernel reservation.
- The Gen8 driver consumes [factory operating points](../../../../../drivers/board/fairlady/Gen8Profile.h) after the live chip and profile match. The [S3910 driver](../../../../../drivers/board/fairlady/touch_plz110.c) checks the panel, power handoff and sensor coverage before touching the SPI controller. It posts to the common input queue.
- The standard DSU loader and updater share the `dsu-darwin` boundary. Never copy the extent list from another installation.
- Both radios share supplies. The C.25 drivers leave the UFS parent rail S7F untouched. The Bluetooth files come from the handset. Its base NVM includes BCS tags 292 and 293, so only the phone's calibration tags are appended.
- The bootloader leaves GPIO 64 and 65 muxed to I²C with the GPIO output latch enabled. Check the mux and idle levels on every transfer. The gauge and RTC report readings without changing charge policy, the PMIC counter or its alarm.
- Recheck the panel and the [OnePlus kernel sources](https://github.com/OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_sm8850/tree/d447f713d6403f707a2910383495f4ada98cfa4d) before adding display commands. AC285, other firmware revisions and different storage layouts are unverified.

## Board wiring and remaining work

These bindings come from the C.25 FDT and the OnePlus kernel.

| Area | Starting point |
| --- | --- |
| Brightness, refresh and AOD | [AA616 command tables](https://github.com/OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_sm8850/blob/d447f713d6403f707a2910383495f4ada98cfa4d/vendor/qcom/opensource/display-devicetree/oplus/panel/dsi-panel-AA616-P-7-A0020-dsc-cmd.dtsi). The panel switch measured 8.24 ms per scan on INTF 1. The brightness slider uses DCS 0x51 up to 3515. AOD still needs its own entry and wake sequence. |
| Left action button | [Project 25821 input map](https://github.com/OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_sm8850/blob/d447f713d6403f707a2910383495f4ada98cfa4d/kernel_platform/qcom/opensource/devicetree/oplus/tp/fairlady-oplus-tp-25821.dtsi#L139-L164). Both the running tree and the vendor source identify `oplus-magic-buttom` on TLMM GPIO 97, active low, Linux key code 735, with 32 ms debounce. The common input queue delivers a momentary HID telephony button (0x2d) to SpringBoard. |
| Haptics | [PMIH010x platform data](https://github.com/OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_sm8850/blob/d447f713d6403f707a2910383495f4ada98cfa4d/kernel_platform/qcom/opensource/devicetree/oplus/oplus_misc/oplus-misc-25821.dtsi#L1-L21). Uses the [shared driver](../../../../../drivers/board/haptic_pmih.c) using this actuator's own calibration. |
| Wi-Fi and Bluetooth | [Peach PCIe](https://github.com/OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_sm8850/blob/d447f713d6403f707a2910383495f4ada98cfa4d/vendor/qcom/opensource/wlan/wlan-devicetree/canoe-peach-cnss.dtsi#L68-L130) and [WCN786x UART](https://github.com/OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_sm8850/blob/d447f713d6403f707a2910383495f4ada98cfa4d/vendor/qcom/opensource/bt-devicetree/canoe-wcn786x-bt.dtsi#L38-L100). Peach uses the built-in backend with the permanent address from ColorOS. Bluetooth uses a separate Brahma firmware set on SE18 and shares power rails with Wi-Fi. |
| Battery | [Charging and gauge nodes](https://github.com/OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_sm8850/blob/d447f713d6403f707a2910383495f4ada98cfa4d/kernel_platform/qcom/opensource/devicetree/oplus/oplus_chg/oplus-chg-25821.dtsi#L2366-L2455). ColorOS identifies an NFG8011B on SE13 (GPIO 64/65) at I²C address `0x55`. Keep charging control separate from telemetry. |

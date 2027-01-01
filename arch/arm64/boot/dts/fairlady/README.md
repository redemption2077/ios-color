# OnePlus 15T (`fairlady`)

| Property | Verified configuration |
| --- | --- |
| Hardware | PLZ110, project 25821, SM8850, 16 GB / 512 GB |
| Android | ColorOS 17.0.2.301 CN01, C.25, Android product `OP64DDL1`, DT index 8, overlay 4 |
| Display | 1216 × 2640 AA616 P-7-A0020, 4864-byte stride |
| Input | Synaptics S3910 on QUP4 SPI19. PON RESIN is volume up, PMH0101 GPIO6 is volume down. |
| GPU | Adreno 840 v2, KGSL chip ID `0x44050a01` |
| Build | `BOARD=fairlady bash ios-hyper-build.sh` · [device guide](../../../../../Documentation/fairlady.md) |

[board.dts](board.dts) and [soc.dtsi](soc.dtsi) feed [the shared board generator](../../../../../tools/boards.py). The Android vendor DTB, ABL's live FDT and the device tree passed to XNU each serve a different purpose. The host checks the C.25 files. PEI checks the actual memory map, KGSL configuration, TSENS and touch wiring on each boot.

The `boot` node gives generic bench tools conservative defaults. The installed boot image takes its command line from `step_boot` in [ios-hyper-build.sh](../../../../../ios-hyper-build.sh). Its kernel uses [fairlady.config](../../../configs/kconfig/fairlady.config).

## Shared hardware and board differences

- [Mu](../../../../../uefi/board-pkg.py) derives the OnePlus package from the same SM8850 package as the other boards. PLZ110 keeps the display mappings across UEFI initialization and releases the old UFS mapping. XNUP resides inside the XBL Kernel reservation.
- The Gen8 driver consumes [factory operating points](../../../../../drivers/board/fairlady/Gen8Profile.h) after the live chip and profile match. The [S3910 driver](../../../../../drivers/board/fairlady/touch_plz110.c) checks the panel, power handoff and sensor coverage before touching the SPI controller. It posts to the common input queue.
- The standard DSU loader and updater share the `dsu-darwin` boundary. Never copy the extent list from another installation.
- Recheck the panel and the [OnePlus kernel sources](https://github.com/OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_sm8850/tree/d447f713d6403f707a2910383495f4ada98cfa4d) before adding display commands. AC285, other firmware revisions and different storage layouts are unverified.

## Hardware reference for open items

These bindings come from the C.25 FDT and the OnePlus kernel. Confirm each function on the phone before changing its status.

| Area | Starting point |
| --- | --- |
| Brightness, refresh and AOD | [AA616 command tables](https://github.com/OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_sm8850/blob/d447f713d6403f707a2910383495f4ada98cfa4d/vendor/qcom/opensource/display-devicetree/oplus/panel/dsi-panel-AA616-P-7-A0020-dsc-cmd.dtsi). Confirm the panel ID and measure scanout as well as compositor timing. Check low-power entry and wake separately. |
| Left action button | [Project 25821 input map](https://github.com/OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_sm8850/blob/d447f713d6403f707a2910383495f4ada98cfa4d/kernel_platform/qcom/opensource/devicetree/oplus/tp/fairlady-oplus-tp-25821.dtsi#L139-L164). Both the running tree and the vendor source identify `oplus-magic-buttom` on TLMM GPIO 97, active low, Linux key code 735, with 32 ms debounce. Verify the physical input and route it through the common input queue. |
| Haptics | [PMIH010x platform data](https://github.com/OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_sm8850/blob/d447f713d6403f707a2910383495f4ada98cfa4d/kernel_platform/qcom/opensource/devicetree/oplus/oplus_misc/oplus-misc-25821.dtsi#L1-L21). Compare with [pandora's driver](../../../../../drivers/board/haptic_pmih.c) using this actuator's own calibration. |
| Wi-Fi and Bluetooth | [Peach PCIe](https://github.com/OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_sm8850/blob/d447f713d6403f707a2910383495f4ada98cfa4d/vendor/qcom/opensource/wlan/wlan-devicetree/canoe-peach-cnss.dtsi#L68-L130) and [WCN786x UART](https://github.com/OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_sm8850/blob/d447f713d6403f707a2910383495f4ada98cfa4d/vendor/qcom/opensource/bt-devicetree/canoe-wcn786x-bt.dtsi#L38-L100). Verify the shared supplies, board file and power order before enabling the radios. |
| Battery | [Charging and gauge nodes](https://github.com/OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_sm8850/blob/d447f713d6403f707a2910383495f4ada98cfa4d/kernel_platform/qcom/opensource/devicetree/oplus/oplus_chg/oplus-chg-25821.dtsi#L2366-L2455). Identify the gauge on SE13 at I²C address `0x55` before interpreting readings. Keep charging control separate from telemetry. |

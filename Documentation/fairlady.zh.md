# 一加 15T 构建、安装与恢复

[English](fairlady.md) · [设备配置](../arch/arm64/boot/dts/fairlady/) · [功能进度](../README.zh.md)

适用机型为国行 PLZ110，项目 25821，Android 产品名 `OP64DDL1`。实测设备为 16 GB + 512 GB，ColorOS 17.0.2.301 CN01（`PLZ110_11.C.25_1250_202612042338`），AA616 面板、Adreno 840 v2。其他面板、固件和槽位布局尚未验证。

## 当前实测范围

实测机由 B 槽启动 ColorOS。A 槽原本标记为不可启动，保留了版本不同的底层固件。安装时仅替换 `boot_a`，不复制 B 槽固件，也不安装开机自动切槽服务。

已验证八核运行、原生 UFS、重启后恢复 Data、打开「设置」、上滑回桌面和返回 ColorOS。128 GB 和 256 GB 两种 DSU 的系统卷均通过 `--compare` 读回校验。256 GB 从公开源码重新构建并全新安装，「关于本机」显示 256 GB。恢复原厂 `boot_a` 命令只在主机上验证过。

## 准备 Mac

使用已选中完整 Xcode 的 Apple Silicon Mac，工作路径避免空格。首次构建建议预留约 100 GB，含输入文件和中间产物。开发环境使用 macOS 27.3、Xcode 27.3，主构建用 Python 3.15，Mu 使用独立的 Python 3.14 环境。

先装好 Android platform-tools 和 [rustup](https://rustup.rs/)。主机工具包括 [ipsw](https://formulae.brew.sh/formula/ipsw)、[ldid](https://formulae.brew.sh/formula/ldid) 和 [7-Zip](https://formulae.brew.sh/formula/sevenzip)。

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

另需 [theos/sdks 的 iPhoneOS16.5.sdk](https://github.com/theos/sdks/tree/104bd6cc8924fcdef1cd9de0bd59d27b9272defb/iPhoneOS16.5.sdk)。默认放在 `.tools/theos/sdks/iPhoneOS16.5.sdk`。已有 Theos 时可设置 `THEOS` 指向含 `sdks/` 的目录。

## 只读提取与本地构建

准备 iPhone 11（iPhone12,1）的 iOS 27.0 / 24A437 IPSW。连接一台运行 ColorOS B 槽的手机，**打开 Wi-Fi** 和 USB 调试，确保 ADB Shell 已有 root 权限。首次提取要使用一个新目录，同一固件以后可以直接复用。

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

提取完可以断开手机。构建会校验 IPSW 及其中三个卷的摘要，只读挂载原始卷，生成设备配置、Mu、XNU、用户态、系统卷和启动菜单。路径和变量可写入本地忽略的 `ios-hyper.conf`。更新时保留 `private/PLZ110/config/` 中的本机身份。不同设备使用不同的 `WORK`。

提取前在 ColorOS 中打开一次蓝牙，确认日期和时间正确。脚本会读取出厂无线校准数据、控制器地址和 PMIC 时钟偏移，配对密钥留在 ColorOS。请将这些数据、固件、成品镜像和实机日志保留在本地。

旧提取目录缺少 `wlan0.permanent` 或 `bluetooth.controller` 时，对应的无线功能会保持关闭。升级时将 `PHONE_PULL` 设为新目录，重新运行上面的提取和构建命令。要单独关闭蓝牙，可用 `FAIRLADY_BT=0 ONLY=boot bash ios-hyper-build.sh` 重新构建菜单，Wi-Fi 仍可独立启动。

### 增量构建

已有完整产物时，`ONLY` 只运行一个阶段，`STEP` 从指定阶段继续到结束。以下命令均沿用上面的环境变量。

| 修改范围 | 构建命令 |
| --- | --- |
| 仅启动参数 | `ONLY=boot bash ios-hyper-build.sh` |
| 启动菜单、加载器 | `STEP=loader bash ios-hyper-build.sh` |
| UEFI | `STEP=uefi bash ios-hyper-build.sh` |
| 内核或设备配置 | `ONLY=kernel bash ios-hyper-build.sh`，再执行 `STEP=loader bash ios-hyper-build.sh` |
| 系统资源、启动服务 | `STEP=small bash ios-hyper-build.sh` |
| 注入库、图形栈 | `STEP=libraries bash ios-hyper-build.sh` |

首次启动默认沿用上游的资源裁剪。只有专门研究设置助理时才用 `ALLOW=purplebuddy STEP=small bash ios-hyper-build.sh` 保留完整资源，此变体尚未上机。

结束后可以按逆序卸载三个只读卷。下次重建用户态前用 `ONLY=unpack bash ios-hyper-build.sh` 重新挂载。

```sh
hdiutil detach "$WORK/ios27/cryptex/app"
hdiutil detach "$WORK/ios27/cryptex/os"
hdiutil detach "$WORK/ios27/rootfs"
```

## 安装前

> [!WARNING]
> 以下操作会修改手机存储和启动状态，存在无法启动及数据丢失的风险。先阅读[安全说明](../SECURITY.md)。把个人数据、两槽关键分区和主备分区表备份到手机之外并核验。确认能用按键进入 bootloader fastboot，且有独立恢复 B 的办法。提前充足电，iOS 电量读数暂不可靠。

确认 Bootloader 已解锁，B 槽当前活动并标为启动成功，没有待完成的 OTA 或快照合并。[安装器](../tools/ios-hyper/phone/ios-hyper-setup.sh)还会匹配原始启动分区摘要。同型号的另一台手机也可能因 A 槽历史不同而被拒绝。若检查失败，请先查清差异，保留所有保护条件。小米的 Windows 向导和跨槽复制流程不适用于 15T。

**首次安装**先读取两槽原始启动分区的摘要，逐项比对安装脚本中的允许值，确认匹配再分配 DSU 空间。实测机有 root 权限且 B 槽 boot 与原厂一致。已经装过菜单时，A 槽内容会变化，应核验另外保存的原始备份。

```sh
adb exec-out su -c 'sha256sum /dev/block/by-name/boot_a /dev/block/by-name/boot_b'
grep -E 'stock_a=|boot_b.*= [[:xdigit:]]{64}' tools/ios-hyper/phone/ios-hyper-setup.sh
```

### 一、首次分配空间

128 GB 和 256 GB 都从 Android 可用空间分配。另需 1 GiB 辅助镜像、一份系统卷临时副本和 16 GiB 预留空间。Android 在 `/data/gsi/dsu/ioshyper` 创建 DSU，不改动 GPT 和 `super`。选好容量后先运行检查。

```sh
PHONE=tools/ios-hyper/phone
OUT="$WORK/out"
GB=256  # 或 128
IOS_HYPER_CHECK_ONLY=1 bash "$PHONE/install-system.sh" "$OUT/system27.apfs" "$GB"
```

下面第一条命令会**创建 DSU 并写入系统卷**，只在首次安装时使用。第二条核对实际内容。DSU 在 Android 侧应保持 disabled。

```sh
bash "$PHONE/install-system.sh" "$OUT/system27.apfs" "$GB"
python3 "$PHONE/update-system.py" "$OUT/system27.apfs" --compare
```

### 二、安装或更新启动菜单

先将文件放到 Android 临时目录并执行检查。这一步不写启动分区。

```sh
(cd "$OUT" && shasum -a 256 -c SHA256SUMS)
HASH=$(awk '$2 == "boot_a-avb.img" {print $1}' "$OUT/SHA256SUMS")
adb push "$PHONE/ios-hyper-setup.sh" "$PHONE/ios-hyper-switch.sh" "$OUT/boot_a-avb.img" /data/local/tmp/
adb shell "su -c 'cd /data/local/tmp && sh ios-hyper-setup.sh --check boot_a-avb.img $HASH'"
```

检查通过后，下面的命令会**备份并替换非活动的 `boot_a`**，随后读回校验。原始备份保存在 `/data/adb/ios-hyper/stock/boot_a.img`，仍需保留电脑上的独立备份。此时 B 槽仍为活动槽。

```sh
adb shell "su -c 'cd /data/local/tmp && sh ios-hyper-setup.sh boot_a-avb.img $HASH'"
```

### 三、切换与启动

下面的命令会**切到 A 并重启**。进菜单后按音量下选 iOS，短按电源确认。第一项 ColorOS 会返回 B。以后从 ColorOS 再进菜单，只需运行切换脚本。

```sh
adb shell "su -c 'sh /data/local/tmp/ios-hyper-switch.sh'"
```

## 保留数据更新与恢复

- **仅更新启动镜像**时，重复第二、三步即可，保留已安装的 DSU。
- **更新系统卷**时，在 ColorOS B 执行 `python3 "$PHONE/update-system.py" "$OUT/system27.apfs"` 检查写入计划。确认后追加 `--write` 更新 System，完成后用 `--compare` 核对。Data 从第 2,042,368 个 4 KiB 块开始。更新器每次读取实际映射。若内核、注入库或服务列表有改动，同步更新匹配的启动镜像。
- **正常返回**时，五指同时按住屏幕约两秒。内核保存数据和日志后回到启动菜单，选 ColorOS。
- **启动失败**时，能进菜单就先选 ColorOS。否则按键进入 bootloader fastboot。实测机可拔线，长按电源和音量上至震动，松开后在关机状态按住双音量和电源，进入 fastboot 后重新接线。核对设备身份，检查 `fastboot getvar slot-successful:b` 和 `fastboot getvar slot-unbootable:b`。仅在确认是目标设备且 B 健康时，依次执行 `fastboot set_active b` 和 `fastboot reboot`。
- **移除菜单**时，回到 ColorOS B，推送当前安装脚本，先运行 `adb shell "su -c 'sh /data/local/tmp/ios-hyper-setup.sh --check --restore'"`。去掉 `--check` 会恢复并核对原始 `boot_a`，保留 DSU。原 A 仍可能无法启动，请保持 B 活动。
- **彻底删除 iOS 存储**时，先确认活动 DSU 确为 `ioshyper`，另行保存所需数据。在 Android 上以 root 运行 `gsi_tool wipe` 会删除该 DSU 和**全部 iOS 用户数据**。日常升级无需执行。

## 移植要点

BootShim 保留 ABL 传入的 FDT。[PEI](../uefi/fairlady/XblProtocols.c) 核对 XBL Kernel 预留区，将 XNUP 放在 `0xc8000000`，避开本机可用 RAM 之外的小米地址。SM8850 平台初始化保留显示的 SMMU 流，释放旧的 UFS 映射。加载器为八核启动发布副核入口，原生 arm64e 内核使用 43 位用户地址空间和原版 dyld 缓存。

[设备说明](../arch/arm64/boot/dts/fairlady/README.md)列出已验证的硬件绑定，[来源声明](../NOTICE.md)列出参考项目和许可证。早期单核 USB 临时启动及其日志已经归档，相关镜像、时限和数据卷假设仅适用于当时的实验环境。

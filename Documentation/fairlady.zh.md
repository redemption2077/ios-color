# 一加 15T 构建、安装与恢复

[English](fairlady.md) · [设备配置](../arch/arm64/boot/dts/fairlady/) · [功能进度](../README.zh.md)

适用机型为国行 PLZ110，项目 25821，Android 产品名 `OP64DDL1`。实测设备为 16 GB + 512 GB，ColorOS 17.0.2.301 CN01（`PLZ110_11.C.25_1250_202612042338`），AA616 面板、Adreno 840 v2。其他面板和固件尚未验证。构建和安装器仍要求 ColorOS C.25，但允许它位于 A 或 B 槽，菜单写入非活动槽；实机只验证过 C.25 且 ColorOS 位于 B 槽的组合。

## 当前实测范围

实测机由 B 槽启动 ColorOS。A 槽原本标记为不可启动，保留了版本不同的底层固件。安装时仅替换 `boot_a`，不复制 B 槽固件，也不安装开机自动切槽服务。代码会按当前活动槽选择非活动槽，但仍只接受 C.25。

已验证八核运行、原生 UFS、重启后恢复 Data、打开「设置」、上滑回桌面和返回 ColorOS。128 GB 和 256 GB 两种 DSU 的系统卷均通过 `--compare` 读回校验。256 GB 从公开源码重新构建并全新安装，「关于本机」显示 256 GB。恢复启动分区的操作只在主机上验证过。

## 准备主机

构建可在**已选中完整 Xcode 的 Apple Silicon Mac**、**Linux** 或 **Windows 的 WSL 2** 上进行。Linux 和 WSL 使用 Theos 的 cctools ld64 与 LLVM，不依赖 Xcode；手机端步骤和生成的镜像相同。工作路径避免空格。首次构建建议预留约 100 GB，含 IPSW 和中间产物。Linux 验证使用了 Ubuntu 26.04 arm64 和 x86_64；x86_64 上重建并核对了最终 BootShim 与启动镜像打包，但尚未从头跑完完整的 x86_64 构建，也未在真实 WSL 2 上运行。Windows 图形向导仍只面向小米机型。

### macOS

已验证的 macOS 环境使用 macOS 27.3、Xcode 27.3，主构建用 Python 3.15，Mu 使用独立的 Python 3.14 环境。Linux 使用 Ubuntu 的 Python 虚拟环境；fairlady 工具只要求 Python 3.12 或更新版本。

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

### Linux 与 Windows WSL 2

使用 Ubuntu 26.04 或更新版本，可直接安装，也可装在 **WSL 2** 中；支持 x86_64 和 arm64。Windows 用户应把源码和构建产物放在 Ubuntu 的文件系统内，例如 `~/ios-color`，不要放在 `/mnt/c`。准备主机工具不会改动手机。

```sh
git clone https://github.com/redemption2077/ios-color.git
cd ios-color
bash tools/ios-hyper/fairlady/prepare-linux.sh --check
bash tools/ios-hyper/fairlady/prepare-linux.sh --install
export PATH="$HOME/.cargo/bin:$HOME/.local/bin:$PATH"
```

脚本会安装 Ubuntu 软件包，把 Theos 的 Linux 工具链和 `iPhoneOS16.5.sdk` 放到 `.tools/theos`，安装带 `aarch64-apple-ios` 的 Rust 1.99.1、带 `rust-src` 的 `nightly-2026-12-25`、Python 环境、`ipsw` 和 `rcodesign`。LLVM 21 提供 clang 与 Mach-O 辅助工具，Theos 提供支持原生 arm64e 链接的 cctools ld64。Linux 上没有 Xcode 的 `codesign`，控制中心 bundle 由 `rcodesign` 签名。`--check` 只报告缺少的项目。

最后的 BootShim 步骤使用 `host.sh` 已解析的编译器（macOS 使用 Xcode 的 clang，Linux/WSL 使用 LLVM），两端都由 zig 的 lld 链接。Linux 上不再调用 `xcrun`。

Windows 的 WSL 2 还需要一条访问手机的 USB 通道：可用 [usbipd-win](https://github.com/dorssel/usbipd-win) 把设备附加到 WSL 并安装 Linux 的 `adb`/`fastboot`，也可在 WSL 中通过 `PATH` 上的包装脚本调用 Windows 的 `adb.exe`。手机脚本使用 `adb`，不要在 Ubuntu 内以 root 身份运行。

## 只读提取与本地构建

准备 iPhone 11（iPhone12,1）的 iOS 27.0 / 24A437 IPSW。构建会校验其摘要和三个恢复卷；macOS 只读挂载，Linux/WSL 使用共享的 7-Zip 流程。连接一台运行 ColorOS C.25（A 或 B 槽均可）的手机，**打开 Wi-Fi** 和 USB 调试，确保 ADB Shell 已有 root 权限。首次提取要使用一个新目录，同一固件以后可以直接复用。

```sh
export BOARD=fairlady
export WORK="$PWD/build/ios-hyper/fairlady"
export PHONE_PULL="$WORK/coloros"
export IPSW="$HOME/Downloads/iPhone12,1_27.0_24A437_Restore.ipsw"
bash tools/ios-hyper/phone/pull-phone.sh "$PHONE_PULL"
ONLY=check bash ios-hyper-build.sh
bash ios-hyper-build.sh
(cd "$WORK/out" && shasum -a 256 -c SHA256SUMS)          # macOS
(cd "$WORK/out" && sha256sum -c SHA256SUMS)             # Linux/WSL
```

提取完可以断开手机。构建会校验 IPSW 及其中三个卷的摘要，生成设备配置、Mu、XNU、用户态、系统卷和启动菜单；macOS 只读挂载原始卷，Linux/WSL 使用 7-Zip 解包。路径和变量可写入本地忽略的 `ios-hyper.conf`。每个 `WORK` 的身份种子保存在 `$WORK/hakios/identity/fairlady`；新的或空的 `WORK` 不会继承 `private/PLZ110/config/` 中的旧种子。只有旧 `WORK` 的现有启动镜像中已经含有该种子的 `identity=` 参数时，才会把种子一次性复制进这个 `WORK`。需要为其他目录明确沿用某个种子时，请设置 `XDG_CONFIG_HOME`。更新时保留各自的种子，不要两台手机共用一个身份。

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

macOS 构建结束后可以按逆序卸载三个只读卷。下次重建用户态前用 `ONLY=unpack bash ios-hyper-build.sh` 重新挂载。

```sh
hdiutil detach "$WORK/ios27/cryptex/app"
hdiutil detach "$WORK/ios27/cryptex/os"
hdiutil detach "$WORK/ios27/rootfs"
```

Linux 和 WSL 使用共享的 7-Zip 解包流程，不会挂载磁盘映像。需要重新解包时，删除 `$WORK/ios27`，再运行 `ONLY=unpack bash ios-hyper-build.sh`。

## 安装前

> [!WARNING]
> 以下操作会修改手机存储和启动状态，存在无法启动及数据丢失的风险。先阅读[安全说明](../SECURITY.md)。把个人数据、两槽关键分区和主备分区表备份到手机之外并核验。确认能用按键进入 bootloader fastboot，且有独立恢复 ColorOS 当前槽的办法。提前充足电，iOS 电量读数暂不可靠。

确认 Bootloader 已解锁，ColorOS C.25 在 A 或 B 槽活动、健康并已标为启动成功，没有待完成的 OTA 或快照合并。[安装器](../tools/ios-hyper/phone/ios-hyper-setup.sh)会检查 PLZ110 型号和项目号、当前运行的 C.25、活动槽 boot 是否为原厂 C.25、非活动槽的原始 boot 和底层启动链、后续安装的已保存备份、镜像标签和大小，以及保持 disabled 的 DSU。若检查失败，请先查清差异，保留所有保护条件。小米的 Windows 向导和跨槽复制流程不适用于 15T。

**首次安装**会在分配任何空间前读取活动槽 boot 和非活动槽启动链。`install-system.sh` 的只检查模式和 `update-system.py --check-install` 都会先运行 `ios-hyper-setup.sh --check-boot`，通过后才创建 DSU。活动槽必须是 C.25。非活动槽可以保留另一套较旧的固件；其 `xbl`、`xbl_config`、`abl`、`tz`、`hyp`、`aop`、`aop_config`、`devcfg`、`keymaster`、`qupfw`、`cpucp`、`cpucp_dtb`、`shrm`、`uefi`、`uefisecapp`、`featenabler` 及相关 A/B 启动链分区必须齐全、大小一致、非空且有内容。XBL、XBL_CONFIG、ABL 和 UEFI 还需要有效的 64 位 ELF 头。缺失、全零或损坏的目标链会在写入前停止。完整但不同的启动链按较旧/未验证固件接受，不复制也不替换；这不代表任意固件版本都一定能启动。实测机 B 槽是 C.25，A 槽保留上一版固件。

```sh
adb push tools/ios-hyper/phone/ios-hyper-setup.sh /data/local/tmp/
adb shell "su -c 'sh /data/local/tmp/ios-hyper-setup.sh --check-boot'"
```

首次安装先备份非活动槽 boot，再只替换这个分区。已经装过菜单时，非活动槽内容会变化，应核验另外保存的原始备份。

```sh
adb exec-out su -c 'sha256sum /dev/block/by-name/boot_a /dev/block/by-name/boot_b'
grep -E 'stock_c25=' tools/ios-hyper/phone/ios-hyper-setup.sh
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
(cd "$OUT" && shasum -a 256 -c SHA256SUMS)               # macOS
(cd "$OUT" && sha256sum -c SHA256SUMS)                   # Linux/WSL
HASH=$(awk '$2 == "boot-avb.img" {print $1}' "$OUT/SHA256SUMS")
adb push "$PHONE/ios-hyper-setup.sh" "$PHONE/ios-hyper-switch.sh" "$OUT/boot-avb.img" /data/local/tmp/
adb shell "su -c 'cd /data/local/tmp && sh ios-hyper-setup.sh --check boot-avb.img $HASH'"
```

安装器还会检查镜像加载器是否会搜索将要写入的槽。只搜索 `boot_a` 的旧镜像在写入 `boot_b` 时会被拒绝，需要使用当前构建脚本重新生成菜单。

完整读回后，安装器会把菜单不可变内容的摘要（前 92 MiB 和含 AVB footer 的末尾 4 KiB）记录在 `menu_<slot>.sha256`；菜单自己会改写的日志和一次性愿望区不参与摘要。切槽要求存在这份完成记录，因此断电或 `dd` 被打断留下的半成品菜单不能被激活。从没有该记录的旧安装器升级后，请用当前安装器重新安装一次菜单。

检查通过后，下面的命令会**备份并替换非活动槽的 boot 分区**（ColorOS 在 B 时写 `boot_a`，在 A 时写 `boot_b`），随后读回校验。ColorOS 所在槽保持活动。原始备份保存在 `/data/adb/ios-hyper/stock/boot_<slot>.img`，摘要记录在 `SHA256SUMS`，仍需保留电脑上的独立备份。

```sh
adb shell "su -c 'cd /data/local/tmp && sh ios-hyper-setup.sh boot-avb.img $HASH'"
```

### 三、切换与启动

下面的命令会**切到菜单所在槽并重启**（即 ColorOS 当前未使用的槽）。在真正改槽之前，它会用安装时记录的安装器副本运行 `--check-switch`，再次检查活动 C.25 槽、非活动槽启动链和菜单完成记录。进菜单后按音量下选 iOS，短按电源确认。第一项 ColorOS 会返回到它原先所在的槽。以后从 ColorOS 再进菜单，只需运行切换脚本。

```sh
adb shell "su -c 'sh /data/local/tmp/ios-hyper-switch.sh'"
```

## 保留数据更新与恢复

- **仅更新启动镜像**时，重复第二、三步即可，保留已安装的 DSU。
- **更新系统卷**时，在当前运行的 ColorOS 中执行 `python3 "$PHONE/update-system.py" "$OUT/system27.apfs"` 检查写入计划。确认后追加 `--write` 更新 System，完成后用 `--compare` 核对。Data 从第 2,042,368 个 4 KiB 块开始。更新器每次读取实际映射。若内核、注入库或服务列表有改动，同步更新匹配的启动镜像。
- **正常返回**时，五指同时按住屏幕约两秒。内核保存数据和日志后回到启动菜单，选 ColorOS。
- **启动失败**时，能进菜单就先选 ColorOS。否则按键进入 bootloader fastboot。实测机可拔线，长按电源和音量上至震动，松开后在关机状态按住双音量和电源，进入 fastboot 后重新接线。设 `H` 为菜单安装前 ColorOS 所在槽（实测机 `H=b`，ColorOS 在 A 时 `H=a`）。核对设备身份，检查 `fastboot getvar slot-successful:$H` 和 `fastboot getvar slot-unbootable:$H`。仅在确认是目标设备且该 ColorOS 槽健康时，依次执行 `fastboot set_active $H` 和 `fastboot reboot`。
- **移除菜单**时，在当前运行的 ColorOS 中推送当前安装脚本，先运行 `adb shell "su -c 'sh /data/local/tmp/ios-hyper-setup.sh --check --restore'"`。去掉 `--check` 会恢复并核对非活动槽的原始 boot，保留 DSU。若菜单槽没有已保存的原始备份，安装器会拒绝恢复，请用独立备份处理。写入中断后，一个进度标记记录镜像前 4 KiB 和已核验的原厂 boot，恢复可以据此救回半成品菜单；换了其他 boot 或只有过期标记时仍会拒绝。恢复后的槽仍可能无法启动，请保持 ColorOS 活动。
- **彻底删除 iOS 存储**时，先确认活动 DSU 确为 `ioshyper`，另行保存所需数据。在 Android 上以 root 运行 `gsi_tool wipe` 会删除该 DSU 和**全部 iOS 用户数据**。日常升级无需执行。

## 移植要点

BootShim 保留 ABL 传入的 FDT。[PEI](../uefi/fairlady/XblProtocols.c) 核对 XBL Kernel 预留区，将 XNUP 放在 `0xc8000000`，避开本机可用 RAM 之外的小米地址。SM8850 平台初始化保留显示的 SMMU 流，释放旧的 UFS 映射。加载器为八核启动发布副核入口，原生 arm64e 内核使用 43 位用户地址空间和原版 dyld 缓存。

[设备说明](../arch/arm64/boot/dts/fairlady/README.md)列出已验证的硬件绑定，[来源声明](../NOTICE.md)列出参考项目和许可证。早期单核 USB 临时启动及其日志已经归档，相关镜像、时限和数据卷假设仅适用于当时的实验环境。

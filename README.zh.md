# ios-hyper · 一加 15T

[English](README.md) · 简体中文

让一加 15T（`fairlady`，国行 PLZ110）在保留 ColorOS 的同时运行 **iOS 27**。本仓库是 [melvincarroz/ios-hyper](https://github.com/melvincarroz/ios-hyper) 的 fork，在小米 17 Pro 和 17 Pro Max 之外增加第三款 SM8850 设备，共用上游的启动菜单、XNU 内核、图形栈和 APFS 构建工具。

**一加 15T 已从机内存储启动到 iOS 桌面。** 实机可以打开「设置」、从底部上滑回桌面，也能通过启动菜单返回 ColorOS。安装完成后，从菜单启动 iOS 无需连接电脑或通过 USB 传输系统盘。

[构建与恢复](Documentation/fairlady.zh.md) · [设备配置](arch/arm64/boot/dts/fairlady/) · [反馈问题](https://github.com/redemption2077/ios-hyper/issues/new?template=bug.yml)

## 适配进度

实测机型为国行 **16 GB + 512 GB**，ColorOS 17.0.2.301 CN01（C.25），AA616 面板，Adreno 840 v2。iOS 用户态来自 iPhone12,1 的 24A437。

| 模块 | 当前状态 |
| --- | --- |
| 启动与存储 | A 槽 Mu UEFI 菜单，B 槽 ColorOS。八核、原生 UFS、128 GB Android DSU、APFS 系统卷和持久化 Data。 |
| 图形 | Turnip、Metal 转译、GPU 合成、锁屏和 SpringBoard。当前配置请求 60 Hz，GPU 请求上限 422 MHz。 |
| 输入 | S3910 多点触控、上滑回桌面、轻点唤醒、电源键和音量键。 |
| 优先适配 | 控制中心亮度、120 Hz、息屏显示（AOD）、GPU 调频、振动和左侧快捷键。 |
| 尚未接通 | Wi-Fi、蓝牙、电池真实读数。音频、蜂窝通信、相机和其他传感器仍需板级适配。 |

小米机型的功能状态和安装方式见[上游仓库](https://github.com/melvincarroz/ios-hyper)。

## 构建

需要 Apple Silicon Mac、Xcode、匹配的 IPSW，以及已解锁并取得 root 权限的 PLZ110。先按[构建指南](Documentation/fairlady.zh.md)准备环境。手机运行在 ColorOS B 槽时，从仓库根目录执行以下命令。

```sh
export BOARD=fairlady
export IPSW="$HOME/Downloads/iPhone12,1_27.0_24A437_Restore.ipsw"
export PHONE_PULL="$PWD/build/ios-hyper/fairlady/coloros"
bash tools/ios-hyper/phone/pull-phone.sh "$PHONE_PULL"  # 同一版本只需提取一次
bash ios-hyper-build.sh
```

产物位于 `build/ios-hyper/fairlady/out/`，包括 `boot_a-avb.img`、`system27.apfs` 和 `SHA256SUMS`。镜像含有来自本机固件和 IPSW 的内容，请仅在本地使用。

> [!WARNING]
> 当前版本供开发者使用。安装会改写启动分区，操作失误可能导致手机无法启动。写入前先核对两槽固件、备份和恢复方法。15T 安装器仅接受已验证的 C.25 槽位组合，请勿照搬小米的安装步骤或跨槽复制固件。
>
> iOS 中保存的凭据和文件可能被持有设备的人读取。请勿使用个人主账号、支付应用或存放敏感数据。详见[安全说明](SECURITY.md)。

## 参与开发

从 [15T 移植说明](Documentation/fairlady.zh.md)和[贡献指南](CONTRIBUTING.md)开始。早期 USB 实验已归档，后续设备适配统一通过 [ios-hyper-build.sh](ios-hyper-build.sh) 的 `BOARD=fairlady` 入口进行。

感谢 [ios-hyper](https://github.com/melvincarroz/ios-hyper)、HakiOS、UniXNU 社区、Project Silicium 和一加内核开发者。代码来源及各部分许可证见 [NOTICE.md](NOTICE.md)。本仓库仅分发源码。

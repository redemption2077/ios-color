<p align="center">
  <a href="Documentation/assets/fairlady-settings.webp">
    <picture>
      <source media="(prefers-color-scheme: dark)" srcset="Documentation/assets/ios-color-dark.webp">
      <img src="Documentation/assets/ios-color-light.webp" alt="ios-color · 一加 15T 运行 iOS 27 的「设置」页面实拍" width="100%">
    </picture>
  </a>
</p>

<p align="center">
  <a href="README.md">English</a> &nbsp;·&nbsp;
  <a href="Documentation/fairlady.zh.md"><strong>构建指南</strong></a> &nbsp;·&nbsp;
  <a href="arch/arm64/boot/dts/fairlady/">设备配置</a> &nbsp;·&nbsp;
  <a href="https://github.com/redemption2077/ios-color/issues/new?template=bug.yml">反馈</a>
</p>

**ios-color** 是 [ios-hyper](https://github.com/melvincarroz/ios-hyper) 的一加 15T（`fairlady`）移植版。在 A 槽启动菜单中可选择 iOS 27 或 ColorOS。iOS 直接从手机存储启动，无需连接电脑，重启后保留数据。

## 适配进度

国行 PLZ110 · 16 GB + 512 GB · ColorOS 17.0.2.301 CN01　[查看实机照片](Documentation/assets/fairlady-settings.webp)

| &nbsp;模&#8288;块&nbsp; | C.25 实机表现 |
| :---: | --- |
| 启动 | A 槽运行 Mu UEFI 启动菜单，B 槽保留 ColorOS。八个 CPU 核心均已上线。 |
| 存储 | 原生 UFS、128 GB 或 256 GB Android DSU、APFS 系统卷和持久化 Data。 |
| 显示 | AA616 面板实测 120 Hz，支持直接扫描输出和控制中心亮度调节。 |
| 图形 | Adreno 840 v2、Turnip、Metal 转译与 GPU 合成。GPU 随负载在 222 至 726 MHz 间调频。 |
| 交互 | S3910 多点触控、轻点唤醒、电源和音量键、左侧操作按钮及振动反馈。 |
| Wi-Fi | 支持 2.4 和 5 GHz，信道 44 实测可用 160 MHz 频宽。联网时仍可扫描，锁屏唤醒后可继续上网，热点关闭后能自动连回已保存的网络。 |
| 蓝牙 | 通过手机内置的 Brahma 控制器连接 AirPods Pro，已实测播放音频。 |
| 电池 | 能读取 NFG8011B 的电量、电流、电压和温度，插拔 USB 时充电图标及时更新。 |
| 手电筒 | PMH0101 闪光灯可从控制中心开关。 |

**已知问题** · 大号时钟数字内部偶有细纹。「操作按钮」设置页没有机身模型，按键功能正常。USB 能枚举为 Apple iPhone，但 Finder、Xcode 等通过 USB 使用手机的主机服务尚不可用。电量读数仍需验证完整充放电周期。

**尚未接通** · 息屏显示（AOD）、机身扬声器和麦克风、蜂窝通信、相机及其他传感器。

## 从源码构建

> [!WARNING]
> 本项目仍在开发中。安装会改写启动分区，请先核验备份和[恢复方式](Documentation/fairlady.zh.md#保留数据更新与恢复)。请勿使用个人主账号或存放敏感数据。详见[安全说明](SECURITY.md)。

先阅读**[一加 15T 构建与安装指南](Documentation/fairlady.zh.md)**，其中包含环境准备、固件检查、安装和保留数据更新。需要装有 Xcode 的 Apple Silicon Mac，或 Ubuntu 26.04（包括 Windows WSL 2）、iPhone12,1 的 24A437 IPSW，以及一台已解锁、已 root 且运行 ColorOS C.25 的 PLZ110（A 或 B 槽均可）。菜单写入非活动槽；实机只验证过 C.25 且 ColorOS 位于 B 槽的组合。

```sh
export BOARD=fairlady
export IPSW="$HOME/Downloads/iPhone12,1_27.0_24A437_Restore.ipsw"
export PHONE_PULL="$PWD/build/ios-hyper/fairlady/coloros"

bash tools/ios-hyper/phone/pull-phone.sh "$PHONE_PULL"  # 同一固件只需提取一次
bash ios-hyper-build.sh
```

以上命令只读提取手机文件，在电脑上完成构建。产物位于 `build/ios-hyper/fairlady/out/`，包括 `boot-avb.img`、`system27.apfs` 和 `SHA256SUMS`。请将固件和镜像留在本机。小米机型请使用[上游指南](https://github.com/melvincarroz/ios-hyper#start-here)。

## 参与开发

一加 15T 与小米 17 Pro、17 Pro Max 共用 SM8850 驱动和构建流程。开发前可先看[硬件适配说明](arch/arm64/boot/dts/fairlady/README.md)和[贡献指南](CONTRIBUTING.md)。反馈实机问题时，请附完整固件版本、提交号和复现步骤。

感谢 [ios-hyper](https://github.com/melvincarroz/ios-hyper)、HakiOS、UniXNU、Project Silicium 和一加内核社区。各部分的代码来源及许可证见 [NOTICE.md](NOTICE.md)。

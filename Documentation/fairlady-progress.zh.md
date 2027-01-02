# 一加 15T 移植进度

更新于 2027-01-02 · [构建与恢复](fairlady.zh.md) · [设备配置](../arch/arm64/boot/dts/fairlady/) · [硬件来源](../NOTICE.md)

## 从这里接手

主线为 ios-color 的 `main`，保留 ios-hyper 的 Git 历史。与 `upstream/main` 已合到 `b7193c3`。在同一套构建、菜单、存储和更新机制中维护第三款设备 `fairlady`。正式开发一直以已安装系统为起点。旧的 USB 临时启动平台只为回溯特定硬件问题保留，不参与常规构建。

实测环境是国行 PLZ110、项目 25821、16 GB + 512 GB、ColorOS 17.0.2.301 CN01 C.25、DT 8/4、AA616、Adreno 840 v2。用户态来自 iPhone12,1 的 iOS 27.0 24A437，原生 arm64e，43 位用户地址，八核上线。其他固件、屏幕和 A/B 状态请重新调查。

- B 槽保留 ColorOS。A 原先不可启动，两槽 ABL 不同。只替换了 `boot_a`，没有同步底层固件，也没有自动切槽服务。菜单可以选 iOS 或返回 ColorOS。正常退出时五指长按约两秒，等待落盘后选 ColorOS。
- 原厂启动链和分区表已有离线备份。每次写手机前重新确认目标机、备份、回 B 的路径和机主授权。选择 iOS 后 Android 的 ADB 会离线。不要把离线当作启动失败。
- 128 GB 旧系统已按机主决定删除。当前使用 256,000,000,000 字节 Android DSU，原生 UFS。System 是 APFS，Data 是 `ramfs-flash` 持久化存储。Data 边界始终为 2,042,368 个 4 KiB 块，容量为 247,634,460,672 字节。不要改边界或复用上次安装的物理区段表。
- 在原开发机上，私有日志索引见 `build/archive/README.md`。最重要的是第五版的 `display-astro-05` 两份日志。包含身份信息的原始资料留在本机。

## 真机进展

| 批次 | 结果与影响 |
| --- | --- |
| 公开版全新安装 | 从公开的 `b2c7f11` 干净构建，128 GB 换成 256 GB。ColorOS 清除后会留下空目录与槽名，主机安装器已修正检查，仍拒绝已有 DSU。系统读回一致，能进桌面、开设置、上滑回家，「关于本机」显示 256 GB。 |
| 01 | GPU 随负载从 222 调至 726 MHz，亮度可调，双 VIG 直接扫描有效。首次过暗，Wi-Fi 无扫描结果，刷新率上报仍为 60 Hz。 |
| 02 | 扩大 DISPCC 映射，按面板帧周期确认 120 Hz。修复初始亮度和正常退出。主机 umask 077 使小镜像中的目录不可穿越，曾导致欢迎页假死。构建已固定 staging 权限，打包前检查 APFS 实际模式。 |
| 03 | HTT 3.149 使用对应的管理接收环处理，已连接 Wi-Fi 并用 Safari 上网，锁屏后仍可用。控制中心亮度、振动、左侧操作按钮均由机主确认。电量计因误判 GPIO 输出使能跳过。天文扩展因渲染管线失败反复退出。 |
| 04 | SE13 电量计读到 100%、4448 mV、22.95°C，USBIN 有线。Brahma 在 8 Mbaud 加载固件并交给 Darwin，AirPods Pro 成功连接。天文墙纸可打开，原 System 缺失 NanoUniverse 全部 376 份纹理。 |
| 05 | 首次在已安装的 256 GB DSU 上用正式更新器保留 Data 更新。新 System 8,215,175,168 字节。写后整卷读回一致，Data 前 16 MiB 校验值没变，两份元数据保持 45、46 代。启动后桌面、联网、天文墙纸、电量显示正常，AirPods Pro 有声。机主确认状态栏不再晚十几秒。运行约 389 秒，UFS 写入 2,319 次，刷缓存 1,827 次，零错误。正常退出，Data 64、65 代均通过校验。 |

## 关键实现及回归点

- **显示与性能**。面板 1216 × 2640，逻辑渲染 880 × 1912。第五版 INTF 1 实测 8255 微秒，上报 120 Hz。不同应用的实际帧率仍受内容和负载影响。AA616 用 DCS 0x51，常规亮度上限 3515。保留 TSENS、GPU 热降档和 65°C 停机保护。看 `drivers/iokit/MiniIOMobileFramebuffer.cpp`、`drivers/board/backlight.c` 和 `drivers/board/fairlady/Gen8Profile.h`。
- **图形**。在 `MiniIOSurface.cpp` 创建快照前初始化 seed，`BoardGPU.cpp` 允许内核刷新被 Turnip 跟踪的独立快照。Turnip 在释放最后一个引用时清掉复用地址上的旧 ID。上一版出现的失效图层请求在第五版没有再记录。注意这些改动没有解决所有数字内的细纹。
- **状态栏和时间**。`components/statusbar/sb_cellular.c` 在 15T 上首次进入主队列就发布蜂窝不可用状态，其他设备沿用原逻辑。保留 `sb_delay=8` 给应用注册。PMK8850 RTC 为 SPMI 0 的 0x6100，只读计数，通过 ColorOS 提取时测得的 UTC 偏移启动。第五版已在联网前校准。状态栏在同一轮改善，尚未单独分离每项改动的贡献。
- **电池与按键**。NFG8011B 在 GPIO 64/65 的 QUP3 SE0、地址 0x55。C.25 交接配置两线均为 0x2207，均读到高。使用功能复用和空闲检查，按次恢复引脚。只读 SPMI 总线 1 的 USBIN，未接入充电控制。操作按钮为 GPIO 97 低有效，32 ms 去抖，HID Telephony 0x2d。PMIH010x 驱动使用 5882 微秒周期，持续振动上限 1250 mV，短触感上限 3600 mV。
- **无线**。启用 ColorOS Wi-Fi 与蓝牙后重新提取。Peach 走内置 `nw_pk`，需要 ODM 板级文件和本机永久地址。蓝牙使用 SE18、Brahma 2.0、默认 brhbtnv20.bin 和机身校准，避免重复拼接 292/293。不要给 UFS 共用电源 S7F 重新投票。蓝牙可用 `FAIRLADY_BT=0 ONLY=boot` 单独关闭。
- **墙纸**。`components/weather/inject_weather_xr.c` 使 AegirPoster 的显示层、离屏纹理和渲染管线使用一致的兼容格式。保留无显式 tile 存储时的普通渲染分支。`darwin/tools/mkimage26.py` 保留 NanoUniverse 和 WeatherUI 的 376 + 2 个 .art 文件，已与原版逐个比对。

## 下一轮

1. 大号时钟数字内部仍见横纹和颗粒，墙纸编辑器也会出现。先核对相同场景的系统截图和屏幕照片，再区分字形遮罩、Liquid Glass 及面板扫描。第五版日志已有 `HakiosMetal supplies vibrancy`。不要把玻璃效果永久关闭或替换成静态图。入口为 `userland/userland/src/inject_sb.c`、SpringBoardFoundation 的 `SBFLockScreenDateView`、QuartzCore 和 metal2vulkan。
2. 「操作按钮」页缺少机身模型。实体键和动作可用。iPhone 11 源固件没有该页要求的 USDZ，通用 4 MiB 上限也会漏掉 ActionButtonSelector 的 Precomputed IBL。补资源时保留系统机型身份，不要把其他设备的固件或机身模型提交进 Git。
3. 第五版有一次 `com.apple.weatherkit.authservice` 收到信号 11。第四版有一次 `locationd` 信号 11。先确认是否稳定复现，和先前 AegirPoster 的信号 6 分开排查。继续核对电量下降、插拔线、蓝牙重连、通话麦克风和长时间温度。
4. 后续优先考虑真低功耗 AOD、扬声器与麦克风、CPU 调频及休眠、USB 连接。AOD 要核对 AA616 的低功耗进入和退出，单纯降低亮度不能作为验收。基带、定位、相机和其余传感器各自核对固件与供电依赖。

修改后按 [增量构建](fairlady.zh.md) 更新需要的阶段。固件和框架资源变更要区分小镜像与 System。只有后者才需要 `update-system.py`。先用无参数预检，明确获得写入确认后才加 `--write`。已有 DSU 无需重新安装。

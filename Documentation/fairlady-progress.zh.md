# 一加 15T 移植进度

更新于 2027-01-02 · [构建与恢复](fairlady.zh.md) · [设备配置](../arch/arm64/boot/dts/fairlady/) · [硬件来源](../NOTICE.md)

## 从这里接手

主线为 ios-color 的 `main`，保留 ios-hyper 的 Git 历史。本地工作分支已合并 `upstream/main` 的 `974cc10`，其中包含两项 USB 分帧与流控修复。在同一套构建、菜单、存储和更新机制中维护第三款设备 `fairlady`。正式开发一直以已安装系统为起点。旧的 USB 临时启动平台只为回溯特定硬件问题保留，不参与常规构建。

实测环境是国行 PLZ110、项目 25821、16 GB + 512 GB、ColorOS 17.0.2.301 CN01 C.25、DT 8/4、AA616、Adreno 840 v2。用户态来自 iPhone12,1 的 iOS 27.0 24A437，原生 arm64e，43 位用户地址，八核上线。其他固件、屏幕和 A/B 状态请重新调查。

- B 槽保留 ColorOS。A 原先不可启动，两槽 ABL 不同。只替换了 `boot_a`，没有同步底层固件，也没有自动切槽服务。菜单可以选 iOS 或返回 ColorOS。正常退出时五指长按约两秒，等待落盘后选 ColorOS。
- 原厂启动链和分区表已有离线备份。每次写手机前重新确认目标机、备份、回 B 的路径和机主授权。选择 iOS 后 Android 的 ADB 会离线。不要把离线当作启动失败。
- 128 GB 旧系统已按机主决定删除。当前使用 256,000,000,000 字节 Android DSU，原生 UFS。System 是 APFS，Data 是 `ramfs-flash` 持久化存储。Data 边界始终为 2,042,368 个 4 KiB 块，容量为 247,634,460,672 字节。不要改边界或复用上次安装的物理区段表。
- 在原开发机上，私有日志索引见 `build/archive/README.md`。第五版日志为 `display-astro-05`，第六版为 `glass-wlan-06`，第七版为 `band-clock-07`。包含身份信息的原始资料留在本机。

## 真机进展

| 批次 | 结果与影响 |
| --- | --- |
| 公开版全新安装 | 从公开的 `b2c7f11` 干净构建，128 GB 换成 256 GB。ColorOS 清除后会留下空目录与槽名，主机安装器已修正检查，仍拒绝已有 DSU。系统读回一致，能进桌面、开设置、上滑回家，「关于本机」显示 256 GB。 |
| 01 | GPU 随负载从 222 调至 726 MHz，亮度可调，双 VIG 直接扫描有效。首次过暗，Wi-Fi 无扫描结果，刷新率上报仍为 60 Hz。 |
| 02 | 扩大 DISPCC 映射，按面板帧周期确认 120 Hz。修复初始亮度和正常退出。主机 umask 077 使小镜像中的目录不可穿越，曾导致欢迎页假死。构建已固定 staging 权限，打包前检查 APFS 实际模式。 |
| 03 | HTT 3.149 使用对应的管理接收环处理，已连接 Wi-Fi 并用 Safari 上网，锁屏后仍可用。控制中心亮度、振动、左侧操作按钮均由机主确认。电量计因误判 GPIO 输出使能跳过。天文扩展因渲染管线失败反复退出。 |
| 04 | SE13 电量计读到 100%、4448 mV、22.95°C，USBIN 有线。Brahma 在 8 Mbaud 加载固件并交给 Darwin，AirPods Pro 成功连接。天文墙纸可打开，原 System 缺失 NanoUniverse 全部 376 份纹理。 |
| 05 | 首次在已安装的 256 GB DSU 上用正式更新器保留 Data 更新。新 System 8,215,175,168 字节。写后整卷读回一致，Data 前 16 MiB 校验值没变，两份元数据保持 45、46 代。启动后桌面、联网、天文墙纸、电量显示正常，AirPods Pro 有声。机主确认状态栏不再晚十几秒。运行约 389 秒，UFS 写入 2,319 次，刷缓存 1,827 次，零错误。正常退出，Data 64、65 代均通过校验。 |
| 06 | 正式更新器写入并读回 System 8,218,345,472 字节，Data 195、196 两代校验不变。新菜单读回一致，B 槽保留。机主确认挂锁恢复，液态玻璃时钟细纹仍在。Wi-Fi 关联期间做了新的硬件扫描。同一临时热点在 5 GHz 信道 44 上重开 Wi-Fi 也搜不到，改到 2.4 GHz 后立即出现并能连接。关热点约 9.2 秒后重新连回原网络，期间开关闪灭。运行约 855 秒，UFS 写入 3,025 次、刷缓存 2,543 次、零错误。关机阶段记录一次 locationd 信号 11。回到 B 后 Data 第 227、228 代通过校验。 |
| 07 | 仅更新 `boot_a`。第二 MAC 初始化成功，5 GHz 的信道 44（160 MHz）及信道 161（80 MHz）均成功关联，热点掉线两次后自动回到原网络。机主确认 Wi-Fi 和充电响应正常，粗字时钟纹路未变。298 秒正常退出，UFS 2,910 次写入、2,392 次刷缓存、零错误。Data 第 244、245 代校验通过。关机阶段再次记录 locationd 信号 11。 |

## 关键实现及回归点

- **显示与性能**。面板 1216 × 2640，逻辑渲染 880 × 1912。第五版 INTF 1 实测 8255 微秒，上报 120 Hz。不同应用的实际帧率仍受内容和负载影响。AA616 用 DCS 0x51，常规亮度上限 3515。保留 TSENS、GPU 热降档和 65°C 停机保护。看 `drivers/iokit/MiniIOMobileFramebuffer.cpp`、`drivers/board/backlight.c` 和 `drivers/board/fairlady/Gen8Profile.h`。
- **图形**。在 `MiniIOSurface.cpp` 创建快照前初始化 seed，`BoardGPU.cpp` 允许内核刷新被 Turnip 跟踪的独立快照。Turnip 在释放最后一个引用时清掉复用地址上的旧 ID。上一版出现的失效图层请求在第五版没有再记录。注意这些改动没有解决所有数字内的细纹。
- **状态栏和时间**。`components/statusbar/sb_cellular.c` 在 15T 上首次进入主队列就发布蜂窝不可用状态，其他设备沿用原逻辑。保留 `sb_delay=8` 给应用注册。PMK8850 RTC 为 SPMI 0 的 0x6100，只读计数，通过 ColorOS 提取时测得的 UTC 偏移启动。第五版已在联网前校准。状态栏在同一轮改善，尚未单独分离每项改动的贡献。
- **电池与按键**。NFG8011B 在 GPIO 64/65 的 QUP3 SE0、地址 0x55。C.25 交接配置两线均为 0x2207，均读到高。使用功能复用和空闲检查，按次恢复引脚。只读 SPMI 总线 1 的 USBIN，未接入充电控制。操作按钮为 GPIO 97 低有效，32 ms 去抖，HID Telephony 0x2d。PMIH010x 驱动使用 5882 微秒周期，持续振动上限 1250 mV，短触感上限 3600 mV。
- **无线**。启用 ColorOS Wi-Fi 与蓝牙后重新提取。Peach 走内置 `nw_pk`，需要 ODM 板级文件和本机永久地址。蓝牙使用 SE18、Brahma 2.0、默认 brhbtnv20.bin 和机身校准，避免重复拼接 292/293。不要给 UFS 共用电源 S7F 重新投票。蓝牙可用 `FAIRLADY_BT=0 ONLY=boot` 单独关闭。
- **墙纸**。`components/weather/inject_weather_xr.c` 使 AegirPoster 的显示层、离屏纹理和渲染管线使用一致的兼容格式。保留无显式 tile 存储时的普通渲染分支。`darwin/tools/mkimage26.py` 保留 NanoUniverse 和 WeatherUI 的 376 + 2 个 .art 文件，已与原版逐个比对。

## 下一轮

1. 锁屏时钟粗笔画内有细纹，第六版调整 QuartzCore 精度和第七版调整 RenderBox 梯度均无可见改善。保留完整玻璃、字重和动画。下一步优先比较同一画面的系统截图与实拍，定位实际绘制数字的材质输入与最终合成。不要重复试已排除的两条路径。
2. 「操作按钮」页的机身模型：实体键和动作可用。iPhone 11 源固件没有该页要求的 USDZ；本机已用同版本（68.101）框架把 D47/D48/D93/D94 场景补进第六版起的 System（该 USDZ 与 Precomputed IBL 已在其中，已用 APFS 工具核对），真机页面是否显示仍待确认。保留系统机型身份，不要把外部模型提交进 Git。
3. 第五版有一次 `com.apple.weatherkit.authservice` 收到信号 11。第四、六、七版均有 `locationd` 信号 11，后两次在关机期间。先确认是否稳定复现，和先前 AegirPoster 的信号 6 分开排查。继续核对电量下降、插拔线、蓝牙重连、通话麦克风和长时间温度。
4. 后续优先考虑真低功耗 AOD、扬声器与麦克风、CPU 调频及休眠、USB 连接。AOD 要核对 AA616 的低功耗进入和退出，单纯降低亮度不能作为验收。基带、定位、相机和其余传感器各自核对固件与供电依赖。

修改后按 [增量构建](fairlady.zh.md) 更新需要的阶段。固件和框架资源变更要区分小镜像与 System。只有后者才需要 `update-system.py`。先用无参数预检，明确获得写入确认后才加 `--write`。已有 DSU 无需重新安装。

## 第六版 · 锁屏、无线与操作按钮

第五版 `a6d7aa6` 是已验证回退点。再次使用约 54 分钟后正常关机，Data 落盘到第 196 代，UFS 写入 4,346 次，零错误。机主反馈离开覆盖区仍显示之前的网络。Apple80211 收到 47 次扫描请求、一次关联请求。从启动后第 60 秒关联到第 3,016 秒才报告链路丢失。日志环没有保留完整的中段，无法从中测出实际失联延迟。另有 Sileo 的八次信号 10 退出，留待单独定位。

以下改动保留原系统机型。原工作机的测试产物、逐步记录和复现命令索引见 `build/archive/README.md`。

- **Wi-Fi**。原先 `pk.c` 在已关联时跳过硬件扫描，并在查询时给当前路由器续上时间戳。第六版在 15T 的普通站点模式按需做后台被动扫描，十秒内合并重复请求。监听期间在各信道之间回到工作信道，保留初始全频段扫描。只有收到经校验的数据或发送得到确认时才更新当前链路的活跃时间。连续六秒无活动后使用已有的二层保活包，至少间隔两秒重试。连续三次实际发送失败且始终没有有效收发时通知 Darwin，按已有离网流程重启无线固件并公布新扫描结果。扫描失败、掉线和关闭无线时清掉旧结果。主机跑过 `peach_join_test`、`peach_htt_test` 和 `station_test` 的 19 个场景。真机要检查联网期间新热点能否出现，以及关闭已连接热点后状态栏、设置和自动重连是否同步。

- **液态玻璃时钟**。必须保留原版材质、折射、高光、动态字号、字重和动画。实拍的 2、3、0 等数字笔画内部有细纹，越粗越明显，纹路会随数字放大。第五版实测扫描正常且已启用 Metal 的 vibrancy，仍能看到细纹。下一步对比同一墙纸和相似字重，分别看刚点亮、解锁动画和编辑预览。不能用改成实心字或关掉液态玻璃来解决。
- **第六版精度尝试**。仅提升 QuartzCore 的 `sdf_gen_field` 和 `sdf_gen_gradients` 精度，实测观感不变。第七版已移除这个开关。不要直接替换后续玻璃光照变体，`glass_background_sdf_all` 两种常量布局分别为 288 和 368 字节。
- **灵动岛挂锁**。设置密码后上滑会正常要求密码，灵动岛能展开，只有挂锁缺失。两套 iPhone 11 原版动画都在 System 中。`components/island/sb_island.m` 限制细线隐藏逻辑，按视图实际形状判断。原生挂锁动画等到布局有尺寸时再补一次锁定状态，状态变化则取消，认证逻辑未修改。验证时比较首次点亮、再次锁屏和解锁过渡。不要索取或记录密码。灵动岛默认不进系统截图，必要时看实拍。
- **操作按钮**。`darwin/tools/mkimage26.py` 在 fairlady 的 Metal 完整系统卷中保留原 IPSW 的 `Precomputed IBL`。若本机有匹配版本的 `ActionButtonSelector.framework`，可把 `FAIRLADY_ACTION_BUNDLE` 指向其目录，仅补入当前机型回退路径要求的 USDZ。未设置时不引入外部模型。核对 bundle ID、版本、缺文件拒绝、成品中模型和光照文件的逐字节一致性。该模型是原生页面回退使用的 iPhone 外观，非 15T 建模。仍需验证 SceneKit 实机显示。

### 第六版日志与复测

在原工作机查看 `glass-wlan-06`。液态玻璃时钟只记录到配置开启，缺少两个替代管线的成功调用记录。机主确认外观没有改善。保留原材质，继续查真实着色路径。操作按钮模型的显示尚未得到确认。

关联期间日志保留了六条 `scan heard … while associated`，每次发现 50 至 59 个接入点。四次关联前的统计中 5 GHz 管理帧均为零。关闭热点时，系统在第 784.74 秒报告链路丢失，随后 18 次扫描和两次加入失败，均为 ENETDOWN。第 789.30 和 790.80 秒人为发布了电源关和开，第 793.94 秒已连回原网络。这次从加入热点到掉线仅约 4.8 秒，未覆盖无通知离开信号范围的三次探测分支。

## 第七版 · 双频 Wi-Fi 与玻璃时钟

在 06 的 System 和 Data 上只更新 `boot_a`。无线改动走 `ONLY=kernel`，图形走 `ONLY=external`，注入库走 `ONLY=libraries`。更新图形或库后执行 `ONLY=small`，最后依次构建 `loader`、`boot`。每次写入与切槽前单独确认。

- **玻璃时钟**。用 24A437 RenderBox 的 `plane__vertex` 和 `filter_distance_fragment`（常量 `0:uint4:655360,0,0,32`，目标 RGBA8Unorm）重编，模式 10 的函数体和第六版 GPU 缓存一致。第七版试用 Sobel 梯度，12 个模式中只有 9、10 改变。已在真机新缓存比对到模式 10 的新函数体和一条引用管线。机主观察到相同的细纹。这个试验每片元多读八次纹理，已从日常构建撤下，保留本地复现补丁。
- **上游对照**。[ios-hyper #43](https://github.com/melvincarroz/ios-hyper/pull/43) 修正天气地图纹理的用途，[#77](https://github.com/melvincarroz/ios-hyper/pull/77) 修正按钮、标签等表面的缓存同步，两项已合入。[iDroid #5889](https://github.com/tiann/iDroid/issues/5889) 报告发黑和描边发虚，相关的 [#5842](https://github.com/tiann/iDroid/pull/5842) 针对缺少原生 `nullDescriptor` 的驱动。当前 Turnip 提供这项能力。尚未找到与笔画内部细纹吻合的上游修复。
- **扫描和切网**。关联中短暂漏扫工作信道时，允许最近十秒内有实测活动的接入点带原名称、原信息元素和时间戳一起返回。按 BSSID 去重，同名双频仍保留两个物理接入点。成功加入 5 GHz 后一分钟内切换到其他热点，不再触发“5 GHz 加入失败”的全局降级。扫描统计按频段计数。
- **5 GHz 接收**。03 至 05 的四次日志都显示固件扫过 5220 MHz，但关联前的 5 GHz 管理帧计数均为 0。双频同名的家庭网络实际连在 2462 MHz。在第六版确认频段差异后，撤回早期移植对 `nw_pk_dual` 的单板例外，恢复上游 `66f3af4` 的双 MAC 默认值。保留本机的板级校准、区域和 HTT 3.149。主机测试覆盖接收第二个已协商 PHY 的 44 信道广播、保留主 PHY 和拒绝未协商的来源。下次查 `second MAC`、`frames told` 与实际选中频率，5 GHz 联网和蓝牙共存均待实测。若需要恢复第六版的单 MAC 行为可用 `BOOT_ARGS_EXTRA="nw_pk_dual=0"`（第六版的 `m2v_sdf32` 精度开关已随代码移除，不再生效）。
- **已知网络匹配**。已连接的双频同名网络一度被标为未加密和隐藏，已知网络中短暂出现同名条目。同期 Mac 扫到两个频段均有名称、支持 WPA2。需用真机日志对比当前连接、扫描结果和链路事件。保留系统原始提示，不人为改变网络的安全属性。
- **掉线重连**。15T 已经连上后丢失链路时，复用 `sta.c` 的单工作线程暂存扫描和加入请求，首扫就绪后放行。保留首次启用无线的上游初始化逻辑。热点撤销关联且传输正常时走正常离网路径，避免耗尽故障恢复重试。等待过程中手动关 Wi-Fi 会取消排队的重连。主机站点测试 21 个场景通过。第七版两次从断链到回到信道 44 分别为 5.40、5.29 秒。未见第六版重连时的开关闪灭与连续 ENETDOWN。另有一次找不到候选的加入请求，约 3.2 秒后关联成功。还需要在路由器持续开机的情况下走出覆盖区，单独验证无通知失联。
- **电源插拔**。第六版的 NFG8011B 线程每隔十秒才看一次 USBIN。候选沿用 `plug_watch_core.h`，每 250 毫秒只读 USBIN 状态，变化时立即采样，1 秒和 3 秒后复测。静止时仍按十秒周期读电量计。维持温控和读数失败保护，不更改充电策略。原工作线程在主机模拟时间下通过插拔、抖动、读数失败和热保护测试。第七版真机在 218.52 秒、220.56 秒捕获拔线和重新插入。机主确认响应正常，未测 UI 延迟。

## 第八版候选 · 手电筒与 USB（本地，未上机）

2027-01-02 从 main `f3ff117` 派生。只在本机构建，未写手机，未消耗新的写入授权。候选在 `build/ios-hyper/fairlady/simple/`（摘要见本机归档）：`system27.apfs` 含操作按钮模型资源，与第七版相同，未重建 System。小镜像与图形由当前 main 重新构建，不含已撤下的 `m2v_sdf32` 与 Sobel 试验路径。原第五版 `out` 与第六、七版 `next`/`pending` 均未改动；三个 IPSW 只读卷已卸载。

- **手电筒**。C.25 设备树 `pmh0101@1` 有 `led-controller@ee00`（qcom,pmh0101-flash-led）与 `pmh0101-temp-alarm@a00`，和 popsicle/pandora 同一模块、同一 SPMI 从地址。fairlady 板级加入 `torch-pm8350c` 特性与 `torch { flash = <0x1ee>; alarm = <0x10a>; }`，Kconfig 打开 `CONFIG_TORCH`，`step_boot` 的 torch 从 0 改为默认 3（loader 的 `/product/camera` flash 与内核 `/dev/hakios-torch`）。主机侧 `boards.py check`、板级 87、Kconfig 16、bootargs 7 项测试通过；生成表有 `.torch = { 0x1ee, 0x10a }` 与 `CONFIG_TORCH 1`。亮度上限、温度保护和 30 秒超时沿用驱动原有逻辑，未上机。
- **USB**。`hakios_usbmux` 原只认 `modem-sm8850` 特性（fairlady 没有），现在另按 fairlady 名称放行；fairlady 启动行去掉 `usb=0`，由已有的 userland `usb-autostart.sh` 在启动约 6 秒后写 `kern.hakios.usb_enable=2`，走 SM8850 Apple USB Mode 1。只改内核与启动参数，System 不变。实际枚举与传输未上机。
- 已验证新镜像启动行含 `torch=3`、无 `usb=0`（镜像中的 `usb=0` 字符串只来自驱动错误提示），新内核已编入 torch 驱动；`tools/check-publishable.sh` nothing found。以上是构建与主机检查，不是手机测试结果。

## 第八版真机结果（2027-01-02）

正式写入 boot_a 并切 A。机主确认：控制中心有手电筒按钮、开关有 UI 反馈但硬件不亮；USB 插 Mac 没有任何设备；「操作按钮」页仍只有文字、模型区黑。回到 ColorOS B 后读 boot_a 尾部日志（本机 `desktop/torch-usb-08-{1,2}.log`），新镜像确实启动（板级特性含 `torch-pm8350c`，运行时 boot-args 有 `torch=3`、无 `usb=0`）：

- **手电筒**。驱动读到四通道模块（type `0x18`、subtype `0x07`、rev `0x01`），flash 通道 514（`0x1ee00`）和温度报警通道 492（`0x10a00`）都归本系统；Darwin 的亮度请求记录为 `torch: ON`，驱动写入并读回成功。C.25 相机设备树把主摄/长焦闪光灯指向 `pmh0101_flash_led1`，其 `led-sources` 为 `<2>,<3>`（模块通道 1、2），原驱动只开通道 0（led-0）；Android 的 `leds-qcom-flash.c` 还以 5 mA 档分通道写电流，并在 probe 写 `TORCH_CLAMP`（`0xed`，本机应为 `0x31`），原实现未写，寄存器转储里 0xed 为 0。
- **USB**。内核没有任何 `usb: SM8850 DWC3` 行；rc.jobs 中的 `usb-autostart.sh` 以 `dash[56] ends by signal 9, reason namespace 28 code 0x105` 结束（`OS_REASON_PAC_EXCEPTION`），6 秒后的 sysctl 从未执行。同类的 `/var/jb/bin/sh` 后台脚本也有此现象。
- **操作按钮模型**。System 里 `ActionButtonSelector.framework` 的 USDZ（2,146,389 字节）和 `Precomputed IBL`（4,387,348 字节）都在（`apfs.py ls` 核对）；页面仍黑，问题在显示路径，不是缺资源。
- 回 B 后核对：boot_a 前 88 MiB 仍是第八版，boot_b 为原厂；Data 两代超级块 252/251 校验通过。

## 第九版候选 · 修正手电筒与 USB（本地，未上机）

- **手电筒**。`torch.c` 按板级 `torch { }` 读取 `channels`、`ires_ua`、`max_ua`、`clamp`（缺省保持旧行为）。fairlady 用通道 1、2，5 mA 档，总电流上限 500 mA（设备树 led-max-microamp），`TORCH_CLAMP` 写 `0x31`；IRES 位、每通道 ITARGET、软件 strobe 都按 `leds-qcom-flash.c` 的方式写，关闭时清在用通道的 target 与 timer；故障短路位按在用通道检查。`tools/boards.py` 增加字段与校验，模板补说明；新增 `workbench/devices/phone-torch` 与 `fairlady_led` 场景；主机 34 个 torch 场景通过（临时 macOS shim，只在临时目录）。
- **USB**。fairlady 在 `drivers.c` 调 `hakios_usbmux_init()`，启动行加 `usb_apple=1`，内核启动即建 `/dev/hakios-usbmux`（Apple Mode 1）；`root26-darwin.sh` 不再经 `/var/jb/bin/sh` 的 `usb-autostart.sh`，改为 rc.jobs 直接起 `/hakios/bin/hakios-usbmuxd`（其他板不变）。
- 候选 `W/simple2/out`（摘要见本机归档）：`system27.apfs` 未变。启动行确认 `usb_apple=1`、`torch=3`；生成表 `.torch = { 0x1ee, 0x10a, channels 0x6, ires_ua 5000, max_ua 500000, clamp 0x31 }`；root.apfs 的 `/etc/rc.jobs` 含 `/hakios/bin/hakios-usbmuxd &`。主机 boards 87、kconfig 16、bootargs 7 项通过；未上机。

## 第九版真机结果（2027-01-02）

正式写入 boot_a 并切 A。机主反馈**手电筒正常**；USB 插 Mac 时出现授权提示。Mac 侧 `ioreg` 看到 Apple 的 iPhone（VID `0x05AC`、PID `0x12A8`，USB 2.0 480 Mbps），说明 DWC3 与 Apple USB Mode 1 工作；09 的运行日志确认 `torch:` 驱动通道和开关灯正常、运行末模块读回 dark，`hakios-usbmuxd` 已打开 `/dev/hakios-usbmux` 并完成 `v2.8 -> ack v2.0` 握手。**Xcode 27.3 还不能使用这台手机**：`xcrun devicectl list devices` 只列出原有已配对设备/模拟器，`xcrun xctrace list devices` 也没有它；Mac 的 usbmuxd 日志给出原因：`MuxVersionInput version packet from … too small`。设备端 `hakios-usbmuxd` 的版本体只有 8 字节（major、minor），而主机读取的 `version_header` 是 12 字节（major、minor、padding）：首次握手应为 8 字节帧头 + 12 字节版本 = 20 字节，实际只有 16。后续第十版尝试修正版本应答长度，结果见下。

## 第十版候选 · usbmux 版本应答（本地；真机结果见下）

- `components/usb/hakios_usbmuxd.c`：`MUX_VER_LEN` 8 → 12，版本应答写 major、minor、padding 三个 uint32；撤回此前“强制 2.x 帧头”的尝试（首次握手主机按 8 字节头读）。
- 候选 `W/simple3/out`（摘要见本机归档）：`system27.apfs` 未变。root.apfs 内 `/bin/hakios-usbmuxd` 与第九版二进制不同；启动行仍 `torch=3`、`usb_apple=1`。随后上机，结果见下。

## 第十版真机结果（2027-01-02）

写入第十版并切 A。USB 仍枚举为 Apple iPhone，手电筒行为未变。Mac 的 usbmuxd 不再报 `MuxVersionInput … too small`，并记下 `device connected`，说明 12 字节版本体已经生效。但后续 mux 协议仍有问题：`MuxInterfacev2Receive expected sequence 0 got 1`（设备第一帧 v2 的序号从 1 开始，主机期望 0）、`Received 72, expected 36 bytes`（两条 mux 帧落在同一次 USB 读取里）、多次 `TCP packet with no ACK`，之后 `Failed to connect to lockdownd … kAMDTimeOutError`。`xcrun devicectl list devices` 和 `xcrun xctrace list devices` 仍不列出这台手机，Xcode 暂不可用。

结论：第十版只完成了版本包长度这一步；USB 数据 / lockdownd / CoreDevice 仍未通，Xcode 暂不可用。已合入 main；后续需要修正 mux 序号与分帧。

## 2027-01-03 · 安装链与主机收尾（主机验证，未写手机）

- 已合入上游 USB 分帧修复，保留本机 12 字节版本应答和 fairlady 驱动接线。设备第一条 v2 帧现在从序号 0 开始、连续递增，重新握手也从 0 开始；主机 C 测试覆盖了这三项。USB 枚举、lockdownd、Finder/Xcode 的 15T 实机结果仍待单独记录。
- BootShim 最终打包改为使用 `host.sh` 解析的编译器和 zig lld，Linux 不再调用 `xcrun`。Ubuntu 26.04 x86_64 上实际重建了 176 字节 v10 shim、核对摘要并完成 `ONLY=boot` 的启动镜像打包；完整 x86_64 从零构建仍未运行。
- PLZ110 首次安装前检查非活动槽完整的 XBL、XBL_CONFIG、ABL、UEFI 及相关启动链分区；允许完整但版本不同的旧链，拒绝缺失、全零或不是 64 位 ELF 的核心组件。只备份 boot，不复制底层固件。
- `install-system.sh` 的只检查模式和 `update-system.py --check-install` 在分配 DSU 前运行上述预检。
- 菜单安装后记录不可变内容的完成摘要；菜单日志和一次性愿望所在的 92–95 MiB 范围不参与。切槽前用记录的安装器副本复核活动槽、目标启动链和完成记录。写入中断留下标记，允许凭有效备份恢复局部写入；过期标记或换了 boot 时拒绝。
- 新 `WORK` 不再继承旧的全局身份；旧 `WORK` 只有现有启动镜像确实含有旧种子时才迁移。旧小米 `phone/.done` 缓存会把 `boot_a-vbmeta.bin` 迁移为 `boot-vbmeta.bin`。
- 以上均为代码和主机/模拟测试结果；新安装链、A 槽启动和中断恢复尚未在真机写入或切换。

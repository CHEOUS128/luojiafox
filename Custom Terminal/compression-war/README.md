# 压片战争：实时仿真与策略对比

目录整理后，本项目与两个终端、游戏一起放在 `Custom Terminal`。下方 2026 视频链路记录是归档参考；今年串腿步兵从 [2027 工程](../../2027_infantry/README.md) 开始，旧工程从 [2026 归档](../../2026_infantry/README.md) 查阅。

**先用这个入口跑实时画面。** 视频按原速度输入，实际经过缩小、H.264编码、封包、限速、接收解码和窗口显示，处理耗时由这台Windows电脑实际测量。

想看不同压缩方案的画质、帧率和延迟，用本目录的独立仿真。想看三路队友录像和三维场馆，打开[自定义客户端的本地测试](../luojiamaster/README.md)。公开演示使用实车图传录像，新电脑生成样片的方法见下方「第一次用」。把已选方案接到其他车，按 [客户端部署教程](../luojiamaster/部署教程/README.md) 对齐Jetson封包、C板DMA转发和客户端；C板旁路的仿真通过不能代替真实出口验证。

2026-11-09双包基线已完成验收并经CH确认，作为后续压缩与还原方案比较的里程碑。

**策略探索现已接入。** [策略使用说明](docs/策略试验使用说明.md)给出队员可直接运行的入口；[本轮对比与验收](docs/验收/策略探索-2026-11-09.md)区分收益、失败轮次和未上车验证项。39份可复现配置覆盖编码、灰度/粗颜色、分辨率、帧率、降噪和接收后处理，不限制后续增加方案。原始基线保留为`profiles/baseline.ini`。

**本轮上车档选 B**。彩色、完整视野、`320×256`、目标 20 fps，H.264 每 20 帧安排一次关键帧。仿真用 `profiles/one-320-gop20.ini`，双击 `scripts/启动-B方案.bat` 直接跑。以上是 Windows 仿真结果：四轮一分钟测试中稳态最低 19 fps、典型延迟约 0.1 秒，故意漏一包时约 0.86 秒恢复。**2026-11-12，Jetson `quality` + C板DMA转发已经接回官方图传，由CH确认实车出画正常。** 现役运行和部署统一看[Jetson现役部署与维护](../../2026_infantry/autoaim/README.md)；仿真时延不作为官方链路实测时延。

已有本机结果时双击`scripts/启动-策略对比.bat`；队员首次生成对比：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File '.\scripts\运行-策略对比.ps1' -InputPath 'D:\视频\比赛录像.mp4'
```

需先完成下方编译与FFmpeg准备；对比导出另需Python、numpy、Pillow。各档真实运行后再离线导出，播放器提供保留真实延迟/冻结的操作体验，以及缺帧留空的同源帧画质对照。现役目录、维护传输及编译统一见[Jetson现役部署与维护](../../2026_infantry/autoaim/README.md)。


| 原始对照基线（保留） | 约束 |
|---|---|
| 图像 | 彩色、完整视野、等比缩小补边，192×152 |
| 帧率 | 默认20 fps，目标最高25 fps |
| 每包 | 300 B数据段 = 4 B内层头 + 最多296 B H.264 + 补零；外层含CRC共309 B |
| 每帧 | **包括关键帧在内，最多2包、592 B净码流**；超限整帧丢弃并恢复关键帧 |
| 通道 | 50包/秒，每包实际间隔至少20 ms，迟到不突发补发 |
| 编码 | H.264、GOP10、约74.5 kbps、VBV4736 bit，去除SEI说明 |
| 模拟边界 | C板旁路、理想通道；不含未测量的VT03→VT13额外延迟与丢包 |

60秒实际窗口验收：57个稳态完整秒最低19 fps，延迟中位94.7 ms；1200帧独立收包重放像素一致。**本机结果不等于Jetson或实车图传性能。**

## 第一次用：从源码到画面

需要完整克隆`luojiafox`，保留同级`luojiamaster`提供的第三方解码库与头文件。实时窗口只支持Windows；旧离线模式仍可在Windows/Linux编译。仓库不提交生成的exe和大视频素材。

准备：

1. Visual Studio 2022的“使用C++的桌面开发”，含Windows SDK、CMake和Ninja。
2. 带`libx264`编码器的`ffmpeg.exe`，放在本目录根部。基线使用7.1.1-essentials，可从队内获取已验证版本。SHA256：`b90225987bdd042cca09a1efb5e34e9848f2d1dbf5fbcd388753a44145522997`。
3. 仓库自带队内实车图传样片 `luojiamaster/源码/tests/fixtures/测试画面.h265`。下面的脚本把约 2 秒的原录像循环成 15 秒 MP4，新电脑也能展示。1.18 GB 的工业相机原片只在完整回归时使用。

在 `Custom Terminal` 目录打开PowerShell，执行：

```powershell
Set-Location -LiteralPath '.\compression-war'
powershell -NoProfile -ExecutionPolicy Bypass -File '.\scripts\编译-实时仿真.ps1'
if ($LASTEXITCODE) { throw '编译失败，请查看上方原始错误' }
powershell -NoProfile -ExecutionPolicy Bypass -File '.\scripts\生成演示视频.ps1'
if ($LASTEXITCODE) { throw '演示视频准备失败' }
& '.\scripts\启动-实时仿真.bat' '.\素材\演示-实车图传.mp4'
```

打开窗口后点“开始”。编译脚本会在缺失时建立`C:\rm26cw → 当前仓库的 Custom Terminal`的junction，并在编译前核对指向；已有链接指向别处时直接报错，不覆盖。构建源为`C:\rm26cw\compression-war`。

有自己的视频时直接运行：

```powershell
& '.\scripts\启动-实时仿真.bat' 'D:\视频\比赛录像.mp4'
```

双击「启动-实时仿真」或「启动-B方案」时，优先播放本机 `素材\car_raw.bgr`（1280×1024、20 fps），其次使用上一步生成的实车 MP4。都没有时弹出文件选择窗口。参数在停止时调整，支持停止、重播、循环和右栏原生 1:1 查看。

## 看什么，怎么判断跑对

- 左栏是原片，右栏只显示真正收到的包所解出的图像；不裁剪或拉伸视野。
- 窗口显示当前帧净码流字节、包数/2、实际包率、解码fps、显示fps、延迟和画面年龄。冻结时年龄继续增加。
- 日志每秒一行`live_probe`；每次运行自动写到新的`runs/live/<时间戳>/`。显示fps统计新画面提交次数，不统计重复重绘。
- 正常档验收：去掉前2秒启动和输入结束后的收尾，每个完整1秒至少提交15张新图。未达标记FAIL，不自动放宽包数或降低分辨率。
- 修改脚本/源码前看[档案索引](档案/README.md)；更换电脑或FFmpeg时另看[离线指南6.1/6.1.1](docs/离线对账指南.md)，不要把色彩范围差异误判为压缩收益。

## 不需要原片的独立真实性复核

仓库保留[原始双包基线证据](evidence/README.md)（约2.3 MB）和[策略探索精选证据](evidence/strategy-milestone/README.md)。重复试跑、原片和逐帧大图不上传。先复核原始基线（按原到包时间重放，约60秒）：

```powershell
.\cw_wire_verify.exe '.\evidence\two-packet-baseline'
```

要求退出码0，输出`pixel_sha256_match=1`。它校验实际309 B外层帧、CRC、2包/592 B上限、20 ms间隔、滚动1秒不超过50包，并使用未修改的客户端解码器重放收到的300 B数据。

更严格地隔离发送端，仅使用收到的包、到包时间和预期像素摘要：

```powershell
.\cw_wire_verify.exe --rx-only '.\evidence\two-packet-baseline'
```

该入口不读取原片、TX记录、summary或仿真观测编号；摘要只用于解码后比较，不帮助恢复图像。H.264的P帧使用此前收到的参考图像，PNG导出大小不代表无线传输字节数。

## 文档与开发入口

| 你要做什么 | 去哪里 |
|---|---|
| 策略配置、同帧/真实时间对比、批量运行 | [策略试验使用说明](docs/策略试验使用说明.md) |
| 收益与代价、60秒重复测试和失败记录 | [策略探索验收](docs/验收/策略探索-2026-11-09.md) |
| Jetson现役源码、传输与编译、实车结果 | [Jetson现役部署与维护](../../2026_infantry/autoaim/README.md) |
| 窗口、参数、时钟、队列、日志、处理接口 | [实时仿真说明](docs/实时仿真.md) |
| 查看本次指标、原始错误、故障注入与离线回归 | [双包里程碑验收记录](docs/验收/双包基线-2026-11-09.md) |
| 独立复核或核对证据文件SHA256 | [证据说明](evidence/README.md) |
| 旧灰度对账、色彩范围与FFmpeg版本坑、HTML播放器 | [离线对账指南](docs/离线对账指南.md) |
| 查旧8包结论及已被替代的记录 | [档案索引](档案/README.md) |

完整回归需要本机另备真实`素材\car_raw.bgr`，它约1 GB，不在GitHub仓库中。普通视频演示和独立收包重放均不需要它：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File '.\scripts\验证-双包实时仿真.ps1' -Full
```

回归包括全丢包冷启动、关键帧超限、定点丢包、真实处理负载、SEI像素一致性、中文路径、横竖屏与变帧间隔，以及60秒实际窗口。旧名`验证-实时仿真.ps1`转入同一套测试，避免维护两套口径。

```text
compression-war/
├── README.md             当前入口与双包约束
├── docs/                 实时说明、离线指南、当前验收
├── evidence/             双包基线、策略对比精选证据和文件摘要
├── 档案/                 旧档与更正索引
├── scripts/              实时编译、演示、启动、验证；旧离线脚本保留
├── src/                  实时与离线管线、封包、限速、宽字符平台封装
├── live_rx/              实时接收解码快照及来源SHA256
├── rx/                   精简PCH，供原始客户端解码器编译
├── profiles/             基线和各候选方案参数
├── tests/                协议与解码一致性检查
└── tools/                方案比较、素材生成与离线播放器工具
```

后续处理从`Engine(Config, Processor preprocess, Processor reconstruct)`扩展，实际工作必须在运行线程内执行并计时。B已作为实车成功组合保留；后续策略继续与原始双包对照比较。文件系统/子进程继续使用`platform_util`宽字符封装；脚本与文档编码约定见仓库交接要求。

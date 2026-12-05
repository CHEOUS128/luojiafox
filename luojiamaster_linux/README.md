# luojiamaster · Ubuntu 22.04 桌面版

**luojiafox 珞珈狐战队 · made by CH**

这是装在队员电脑上的桌面客户端。它和 Windows 同步版共用两个 2027 赛事入口、录像、地图和比赛界面。正式入口接收赛况和视频，本地测试用内置的实车录像看画面、试标点。想和队友主动驾驶、实时体验场馆，请打开[局域网游戏 whugamaster](../whugamaster/README.md)。

## 第一次安装

把整个 `luojiamaster_linux` 文件夹复制到 Ubuntu 电脑。打开文件夹，右键空白处选「在终端打开」，复制下面两行。安装需要本机管理员密码，平常打开软件用自己的账号。

```bash
dpkg --print-architecture
bash ./install.sh
```

第一行显示 `amd64` 表示常见的 Intel 或 AMD 电脑，`arm64` 表示 64 位 ARM 电脑。安装入口按架构选择一个客户端包，先核对 SHA256。实车短片随程序提供。完整的架构目录有 `SHA256SUMS` 和对应版本的 `.deb`。安装成功后能看到程序版本号。安装和运行都可以断开外网。

用标准 **Ubuntu 22.04 桌面版**，显卡需要支持 OpenGL 3.3。首次双屏验收建议在登录界面选 **Ubuntu on Xorg**。如果安装时提示缺少桌面系统库，先保留终端所列包名；在装系统或准备离线镜像时补齐同架构的 Ubuntu 桌面运行库，再运行安装脚本。Windows 上的 EXE 和显卡驱动不用拷过来。

## 打开后先试这三件事

1. 按键盘上的 **Super**（带 Windows 图标的键），输入 `luojiamaster`，点队标。选 **2027 高校联盟赛 → 本地测试 · 实车实录 → 红方步兵 3 → 开始测试**。按 **F11** 全屏，按 **H** 换本车视频，按 **M → Esc** 展开再收起地图。
2. 返回赛事，选 **2027 超级对抗赛 → 本地测试 · 实车实录 → 指挥手**。有三路队友录像，默认可看二维全场。想看三维，向队内场馆包维护成员取 `light.mesh` 或 `detailed.mesh`，按下方位置放好后重开。指挥席选精简或精细三维，拖动场地验证坡道有立体高度。
3. 想用双屏，在 Ubuntu「设置 → 显示器」选「联合显示」或「扩展」，不要镜像。重装从 **Esc → 双屏设置** 选正前方的外接屏，正面看工业相机和完整比赛信息，桌边看地图和两位队友。指挥手从顶栏选双屏，正面看主地图，桌边看三路视频。单屏用「在本屏预览桌边信息窗」。

### 双屏标点

重装在桌边二维地图落点，正面按 M 查看同一地标。指挥手在正面地图选择「集合」并落点，桌边视频旁可查看当前标点。两个窗口属于同一个岗位。

## 安装位置、日志和回退

| 我想找什么 | 默认位置 |
| --- | --- |
| 已安装的客户端 | `/opt/luojiamaster/`，程序叫 `luojiamaster` |
| 队友设置 | `~/.config/luojiamaster/队友视角.ini`。首次运行不需要手工创建。 |
| 日志和抓包 | `~/.local/state/luojiamaster/logs/`，按每次启动分目录 |
| 队内三维模型 | `~/.local/share/luojiamaster/arena/`。如果文件管理器看不见 `.local`，在路径栏直接输入这个位置。 |

系统自定义了 `XDG_CONFIG_HOME`、`XDG_STATE_HOME` 或 `XDG_DATA_HOME` 时，分别从对应目录找 `luojiamaster`。运行 `/opt/luojiamaster/luojiamaster --version` 可看程序本身的版本。菜单打不开时，在终端运行同一路径（不加参数），再查看本次日志。三维模型只通过队内提供；缺模型使用同赛季二维底图。

**更新或回退**时先退出程序，并保留之前整份安装目录。进入要使用版本的文件夹，执行 `bash ./install.sh`。**卸载**用 `bash ./uninstall.sh`。卸载会保留自己的日志、设置和场馆资料。从 1.1.0 升级时，安装脚本会在新程序安装成功后清理该版的两个赛程录像软件包。回退至 1.1.0 时用旧版完整安装目录，连同它的录像包一起安装。

## 比赛版验收范围

1.2.0 面向 Ubuntu 22.04，支持 amd64 和 arm64。amd64 虚拟机和 ARM64 模拟环境各通过 15 项检查，两种架构的包均已核对 SHA256。amd64 虚拟桌面实测联盟赛本地选岗、双路视频和 M 大图；从最终包解出的超级对抗赛窗口实按 F11 全屏。真实裁判端和比赛电脑显卡、双屏摆位仍需现场验收。

## 维护者从源码构建

两种架构各在相应的 Ubuntu 22.04 上构建。在仓库根目录构建，保留共享源码 `luojiamaster/源码`、场馆来源说明 `luojiamaster/程序/arena/NOTICE.md` 和本目录。队员安装已生成的包只需当前 Linux 文件夹。构建时需要下载缺少的依赖，打包后队员可离线使用。

```bash
sudo apt update
sudo apt install build-essential cmake ninja-build python3-pip nasm pkg-config curl python3-pil patchelf xorg-dev libgl1-mesa-dev libgl1-mesa-dri libxkbcommon-dev
python3 -m pip install --user cmake==3.31.6
export PATH="$HOME/.local/bin:$PATH"
bash ./luojiamaster_linux/build.sh
```

请在仓库根目录执行构建。输出在 `luojiamaster_linux/packages`。重新发布同一轮修改时更新公共的 `luojiamaster/源码/VERSION`，两边重跑共同测试，再更新[功能和实测记录](../luojiamaster/README.md)。场馆的精细模型和个人日志均不进入软件包。

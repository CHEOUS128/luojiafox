# luojiamaster · Ubuntu 22.04 桌面版

**luojiafox 珞珈狐战队 · made by CH**

这是装在队员电脑上的桌面客户端。它和 Windows 同步版共用三个赛事入口、录像、地图和比赛界面。正式入口接收赛况和视频，本地测试可以开一局、切画面、试标点。

## 第一次安装

把整个 `luojiamaster_linux` 文件夹复制到 Ubuntu 电脑。打开文件夹，右键空白处选「在终端打开」，复制下面两行。安装需要本机管理员密码，平常打开软件用自己的账号。

```bash
dpkg --print-architecture
bash ./install.sh
```

第一行显示 `amd64` 表示常见的 Intel 或 AMD 电脑，`arm64` 表示 64 位 ARM 电脑。安装入口会自己选择对应的程序以及 `packages/common` 里的两份赛程录像，并核对 SHA256。完整的架构目录有 `SHA256SUMS` 和对应版本的 `.deb`。安装成功后能看到程序版本号。安装和运行都可以断开外网。

用标准 **Ubuntu 22.04 桌面版**，显卡需要支持 OpenGL 3.3。首次双屏验收建议在登录界面选 **Ubuntu on Xorg**。如果安装时提示缺少桌面系统库，先保留终端所列包名；在装系统或准备离线镜像时补齐同架构的 Ubuntu 桌面运行库，再运行安装脚本。Windows 上的 EXE 和显卡驱动不用拷过来。

## 打开后先试这三件事

1. 按键盘上的 **Super**（带 Windows 图标的键），输入 `luojiamaster`，点队标。选 **2027 高校联盟赛 → 本地测试 → 实车实录 → 红方步兵 3 → 开始测试**。按 **F11** 全屏，按 **H** 换本车视频，按 **M → Esc** 展开再收起地图。
2. 返回赛事，选 **2027 超级对抗赛 → 本地测试 → 实车实录 → 指挥手**。有三路队友录像，默认可看二维全场。想看三维，向队内场馆包维护成员取 `light.mesh` 或 `detailed.mesh`，按下方位置放好后重开。指挥席选精简或精细三维，拖动场地验证坡道有立体高度。
3. 想用双屏，在 Ubuntu「设置 → 显示器」选「联合显示」或「扩展」，不要镜像。重装从 **Esc → 双屏设置** 选正前方的外接屏，正面看工业相机和完整比赛信息，桌边看地图和两位队友。指挥手从顶栏选双屏，正面看主地图，桌边看三路视频。单屏用「在本屏预览桌边信息窗」。

### 两台电脑试标点

两台电脑进入同一场 2027 本地测试，选「桌上联机」。同一个局域网里，一台选「我建房」，另一台选「加入房间」，都填写房主的局域网 IPv4 地址，选同队不同岗位及同一种素材。两台电脑之间要能通过 UDP 47267 通信。两个独立电脑不要填 `127.0.0.1`。一人进 **M → 标点** 点一处地标，另一人应在同一处看到它；点「收到」，发起人可查看回执。正式入口等实际输入，桌上样例和回执只属于本地房间。

## 安装位置、日志和回退

| 我想找什么 | 默认位置 |
| --- | --- |
| 已安装的程序和完整赛程 | `/opt/luojiamaster/`，程序叫 `luojiamaster` |
| 队友设置 | `~/.config/luojiamaster/队友视角.ini`。首次运行不需要手工创建。 |
| 日志和抓包 | `~/.local/state/luojiamaster/logs/`，按每次启动分目录 |
| 队内三维模型 | `~/.local/share/luojiamaster/arena/`。如果文件管理器看不见 `.local`，在路径栏直接输入这个位置。 |

系统自定义了 `XDG_CONFIG_HOME`、`XDG_STATE_HOME` 或 `XDG_DATA_HOME` 时，分别从对应目录找 `luojiamaster`。运行 `/opt/luojiamaster/luojiamaster --version` 可看程序本身的版本。菜单打不开时，在终端运行同一路径（不加参数），再查看本次日志。三维模型只通过队内提供；缺模型使用同赛季二维底图。

**更新或回退**时先退出程序，并保留之前整份安装目录。进入要使用版本的文件夹，执行 `bash ./install.sh`。**卸载**用 `bash ./uninstall.sh`。卸载会保留自己的日志、设置和场馆资料。首版没有更早的 Ubuntu 发行包可以回退。

## 1.1.0 的实测

| 验了什么 | 看到的结果 |
| --- | --- |
| Intel／AMD 包 | Ubuntu 22.04.5 虚拟机原生编译，16 项自动测试通过。另从官方桌面镜像准备干净环境，断网安装，普通用户从应用菜单进入联盟赛步兵席，F11 全屏到 1920×1080，H 换视角、M 开地图、Esc 返回。视频日志累计显示官方画面 312 帧、工业相机 152 帧。无网卸载后用户日志保留。 |
| 指挥手和重装 | 在同一块虚拟桌面上分别打开主、副窗口。重装桌边两路视频更新，指挥手桌边三路更新，正面能转动三维场馆。精简和精细模型均在此环境实际加载。 |
| Win 与 Ubuntu 同房间 | 两端用同一套房间代码，Ubuntu 发出的点在 Windows 收到的坐标为 (0.25, 0.75)。Windows 点确认，Ubuntu 收到后撤回，Windows 随即收到了撤回。 |
| ARM 包 | ARM64 Ubuntu 22.04 用户环境在 QEMU 中运行，16 项测试通过。断网安装、普通用户打开三个赛事的欢迎页、卸载均通过。实体 ARM 显卡、ARM 岗位整局与物理 HDMI 扩展屏另行实测。 |

[查看 Ubuntu 联盟赛 1920×1080 全屏实图（虚拟机）](../luojiamaster/档案/配图/Ubuntu联盟赛全屏.png)

两种处理器的校验清单分别覆盖本机程序和同一份回放数据。安装前若只取一个架构，保留该架构目录、`packages/common` 和顶层安装脚本即可。

## 维护者从源码构建

两种架构各在相应的 Ubuntu 22.04 上构建。同一份客户端源码在 `luojiamaster/源码`，完整赛程的制作原件在 `luojiamaster_windows/测试素材`。开发者需要一并取到这两个目录。队员安装已生成的包只需当前 Linux 文件夹。构建时需要下载缺少的依赖，打包后队员可离线使用。

```bash
sudo apt update
sudo apt install build-essential cmake ninja-build python3-pip nasm pkg-config curl python3-pil patchelf xorg-dev libgl1-mesa-dev libgl1-mesa-dri libxkbcommon-dev
python3 -m pip install --user cmake==3.31.6
export PATH="$HOME/.local/bin:$PATH"
bash ./luojiamaster_linux/build.sh
```

请在仓库根目录执行构建。输出在 `luojiamaster_linux/packages`。重新发布同一轮修改时更新公共的 `luojiamaster/源码/VERSION`，两边重跑共同测试，再更新[功能和实测记录](../luojiamaster/README.md)。场馆的精细模型和个人日志均不进入软件包。

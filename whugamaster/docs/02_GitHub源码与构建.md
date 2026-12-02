# GitHub源码、运行包与构建

## 玩游戏与改程序是两件事

| 文件 | 用途 | 还需要什么 |
| --- | --- | --- |
| 完整运行包 | 正常开房和浏览器加入 | Windows、浏览器、同一网络；队友无需开发环境 |
| GitHub源码 | 阅读、修改和重新构建 | 完整仓库资源、编译器及对应依赖 |
| 研究归档 | 复核算法实验和逐发记录 | 按各报告的恢复与研究环境要求操作 |

GitHub网页下载ZIP是在拿工程文件，不自动替你安装依赖。完整官方CAD、派生mesh及完整建筑几何JSON按资源来源说明外置，不提交GitHub，也不嵌入正常EXE。QQ完整运行包是让游戏能开房的一套本地文件，不等于把几GB研究原始数据、全部构建缓存一起打包。

本轮只上传工程代码到GitHub；QQ ZIP只在本机准备并给出路径，不上传ZIP，也不创建GitHub Release。

当前分支、发布提交与运行包以[发布记录](../开发记录/建筑规则整合_20261202/发布记录.txt)为准。网页上本机尚未提交的文件不会自动出现在GitHub；不能仅凭本机目录较新就认为其他电脑已拿到同版。

## 获取源码

仓库是[CHEOUS128/luojiafox](https://github.com/CHEOUS128/luojiafox)，游戏工作分支为`whugamaster`，`main`独立。先确认实际发布提交；本机新代码未推送前，远端仍可能是旧版本。在准备保存源码的文件夹打开PowerShell：

```powershell
git clone --branch whugamaster https://github.com/CHEOUS128/luojiafox.git
```

已有仓库时，先查看本地改动，保存自己正在做的工作，再按团队流程拉取。不要用强制重置、清理工作树或覆盖目录来解决版本不一致。也可在对应分支点Code→Download ZIP；这是源码包。完整运行包从队内取得本地QQ ZIP，实际路径见发布记录。

## 从源码目录补齐游戏资源

本轮提供 `准备游戏资源.cmd`，它调用 `tools/prepare_runtime.ps1`。在已拉取完整版本的whugamaster文件夹双击它，按提示选择队内提供的**同版本地QQ ZIP**，以`runtime-package.json`钉住的SHA校验后导入arena场馆/建筑JSON和所需DLL；不覆盖源码、EXE或研究记录，不需要下载URL。

导入前完全退出房主EXE，导入后重新双击；只关房重开不会清除进程内的建筑catalog缓存。

也可在PowerShell明确指定本地文件：

```powershell
.\tools\prepare_runtime.ps1 -Archive 'D:\你保存的完整运行包.zip'
```

脚本会检查版本匹配、ZIP总SHA和逐文件SHA；错误会停止，不能把任意旧包混装。它不安装C++编译工具，不取得几GB研究原始数据。源码能拉到不代表本地模型已经齐备；实际导入和运行是否通过见[发布记录](../开发记录/建筑规则整合_20261202/发布记录.txt)。

## 构建Windows房主EXE

在完整仓库的 `whugamaster` 文件夹运行：

```powershell
.\build.cmd
```

先退出需要替换的房主窗口。脚本使用Windows的.NET Framework 4.x C#编译器，读取 `src/*.cs`，把网页资源和模拟参数嵌入EXE。它还读取同仓库 `luojiamaster` 下的地图图片、队标/字体资源；只下载whugamaster的零散源码可能缺这些文件。

该脚本只重建房主EXE，不自动重建C++自瞄worker，不等于正式运行包已齐备。修改 `simulation-profile.json` 后也要重建EXE；参数被嵌入程序，不能只换旁边的JSON就认为运行值改变。

## 单独构建车辆自瞄worker

当前游戏worker只处理游戏观测协议与虚拟镜头，没有接YOLO图像网络。构建它不需要因为仓库里出现YOLO历史代码就安装整套TensorRT环境。

| 依赖 | 当前代码依据 |
| --- | --- |
| C++工具链 | VS2022 Community的x64 C++环境、CMake、Ninja；脚本目前使用固定的VsDevCmd路径 |
| OpenCV | 当前维护机使用4.12 Windows x64；换电脑须准备兼容安装并配置路径 |
| spdlog | 当前使用1.17.0源码；CMake默认指向同仓库luojiamaster的第三方目录 |
| Eigen / yaml-cpp / json | prepare-dependencies.ps1下载固定版本并核对SHA，保存于autoaim_bridge/_deps |
| 上游算法副本 | autoaim_bridge/vendor/luojiafox_autoaim，与外层原参赛目录分开 |

在 `autoaim_bridge` 中先运行 `prepare-dependencies.ps1`，再运行 `build.cmd`。后者默认写正式bin；做开发对照时应使用它支持的独立输出目录，并保留旧程序。异地OpenCV和spdlog由CMake的 `OPENCV_ROOT`、`SPDLOG_ROOT` 缓存变量配置；设置同名Windows环境变量不代表脚本会自动转发这些值。

源码编译的真实入口与适配说明见[worker说明](../autoaim_bridge/README.md)。本轮不要求普通玩家编译，也不把运行包能够启动写成一台干净电脑已完成源码从零构建。

## 研究构建

当前九个 `WHUGA_RESEARCH_*` 构建宏互斥，研究程序分别输出到独立目录。OBS同类运行选项、D3/C6四臂等可按各自程序帮助组合；这不意味着不同构建宏可同时打开。研究二进制、冻结版本与正式bin不能混用。

恢复旧数据只需按对应目录的压缩清单操作，不会重新发弹：

```powershell
node tests/RestoreAimResearchData.cjs '开发记录/自瞄研究_20261202'
node tests/RestoreAimResearchData.cjs '开发记录/自瞄研究续作_20261202'
```

Node.js主要用于开发验证和数据恢复；正常房主开房与队友浏览器不需要它。研究报告里的Python、PDF、训练环境也不是普通游戏运行依赖。

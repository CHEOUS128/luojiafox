# 自定义终端与体验平台

本目录集中保存四个相互配套的项目。完整保留这四个兄弟目录，可以继续使用现有构建和场馆资源回退路径。

| 项目 | 用途与入口 |
| --- | --- |
| [luojiamaster](luojiamaster/README.md) | Windows 比赛终端；运行 `luojiamaster/程序/luojiamaster.exe` |
| [luojiamaster_linux](luojiamaster_linux/README.md) | Ubuntu 22.04 离线安装包，和 Windows 共用终端源码 |
| [whugamaster](whugamaster/README.md) | 局域网游戏及终端体验、算法对照平台 |
| [compression-war](compression-war/README.md) | 视频压缩、封包和接收链路对照工具 |

2026 全向轮步兵原工程保存在 [2026_infantry](../2026_infantry/README.md)，2027 串腿步兵参赛工程从 [2027_infantry](../2027_infantry/README.md) 进入。历史文件中的旧根路径应按这两个目录区分，不能把旧机器部署记录直接当成今年的部署结果。

终端和压片工具的操作文档中，原来要求“从仓库根运行”的命令，现在从本目录运行。Windows 构建短路径分别指向：

- `C:\rm26build` → 本目录的 `luojiamaster\源码`。
- `C:\rm26cw` → 本目录。

脚本会核对 junction 的实际目标，指错时停止。两处链接只是当前维护电脑的构建入口，GitHub 下载者按各项目 README 准备自己的环境。

游戏的冻结实验和旧提交路径保留原样。原交接附件、哈希与迁移后重新运行的验证分开，见 [交接重定位说明](whugamaster/autoaim_bridge/migration/目录重组校验.md)。

# 2026 全向轮步兵归档

这里完整保留本机任务开始时的 `autoaim` 与 `lower-machine`。其中也包括当时尚未提交的交接说明；本次移动没有改动里面的源码、配置或资源。

- [上位机说明](autoaim/README.md)：原参赛入口为 `autoaim/my_lf_INF_20261025/src/standard_mpc.cpp`。
- [下位机说明](lower-machine/README.md)：2026 全向轮步兵云台的双视频转发及历史验证。
- [归档完整性清单](archive-manifest.json)：1127 个文件的移动前 SHA-256 与大小，路径以本目录为根。

其中 1119 个是原 Git 跟踪的工程文件；另外8个 IDE 本机信息与 `.bak` 备份仍原样留在这台电脑，继续不上传。清单标为 `local_only`，新电脑缺少它们不影响工程校验。`verify_layout.py --strict-local` 可要求本机1127个全部存在。为防 Git 换行转换破坏原始字节，增加了归档属性规则；原1127份文件均未改。

原文中的旧路径属于历史记录。例如原来的 `luojiafox/autoaim` 现在对应 `luojiafox/2026_infantry/autoaim`；原来的终端目录现位于 `../Custom Terminal`。为保留归档字节，未批量改写这些旧文档。

新参赛版本请看 [2027_infantry](../2027_infantry/README.md)。2026 目录不是新轮腿程序的构建入口。

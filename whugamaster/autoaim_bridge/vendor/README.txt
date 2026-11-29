独立游戏算法快照

来源：luojiafox autoaim/my_lf_INF_20261025
基线提交：bf4094f1752e6aafc74a0a758bdb6f07a9be7ff7
日期：2026-11-29

luojiafox_autoaim 内保留构建需要的 32 个上游源码、头文件、参数和 LICENSE。
source-manifest.json 记录复制时的文件 SHA256。此目录视作只读快照，不在这里混入游戏专用改动。
游戏的几何、坐标、噪声与时间适配，以及本轮先验创新/自适应过程噪声，均由桥接目录的显式生成规则实现。
构建时无需读取仓库外层的 autoaim 目录；Eigen、OpenCV、yaml-cpp、spdlog 等第三方构建依赖仍分别准备。

原参赛目录本轮没有修改。迁回候选位于 ../migration；其离线检查不代表完整比赛入口或官方接口已联调。

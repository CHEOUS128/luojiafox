原 Target 时间与单板连续性回归

此目录是独立 CMake 工程，只编译原 Target、Armor、EKF、数学函数和静默日志。
不包含游戏适配、相机、串口、网络、CUDA 或完整 standard_mpc 启动入口。
建议 Debug 构建，保留 Eigen 边界检查；测试断言本身也不会被 Release 禁用。

在已配置 C++ 编译环境的终端，从 autoaim/my_lf_INF_20261025 运行：
  cmake -S tests/target_timing -B <仓库外构建目录> -G Ninja -DCMAKE_BUILD_TYPE=Debug
  cmake --build <仓库外构建目录> -j 2
  ctest --test-dir <仓库外构建目录> --output-on-failure

Windows 运行前应将本机 OpenCV 的 x64/vc16/bin 加到该终端 PATH。
CMake 的 EIGEN_ROOT、SPDLOG_ROOT、OpenCV_DIR 可覆盖为本机已有依赖位置；
本机默认位置与 whugamaster 已存在的构建依赖一致，不下载新依赖。

可选 -DTARGET_BASELINE_DIR=<改前 target.cpp 和 target.hpp 的备份目录>，
会同时生成 target_timing_baseline。它接受同一组断言，旧缺陷应使其返回失败。
前后 Target 都使用当前修复后的 EKF 诊断实现，避免旧三维残差越界遮住时间问题。

覆盖：12/20/60/100 ms 的成功观测间隔、不规则间隔、中间只有 predict 的漏检、
预测副本、换板、phase_jump、180 ms 断档、重复/倒退时间、低速原地旋转，
以及三维/四维 EKF 更新结果和角度残差诊断。
已知板位直接作为匹配后的观测输入，因此结果验证数学组件，不代表整条识别链或比赛验收。

2026-11-29 本机 Debug 对照：修改后 1009 断言通过；改前 Target 有 29 断言失败。
1 m/s 匀速在旧 20/60/100 ms 间隔下分别误估为约 1.667/4.999/8.329 m/s；
修改后均约 1.000 m/s。低速原地旋转时，修改后车心速度接近零，单板仍有绕行速度。

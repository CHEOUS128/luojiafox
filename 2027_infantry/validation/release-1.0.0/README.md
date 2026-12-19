# Luojiafox 1.0.0 收尾验证

本目录补充准备阶段之后的下位机宿主与构建证据，不覆盖 `../20261219` 的原始结果。

- `build-preflight.json`：找到实际Ninja并配置两板，仍因缺ARM Compiler6失败；未完整链接固件。
- `ubuntu-host-ilp32-result.json`：推荐最终宿主结果。原生产类型、源码和断言不替换，明确32位/SSE2/标准float精度，21组通过、0警告。ABI为pointer/long4B、int648B，不等于ARM硬件验证。
- `ubuntu-host-portable-result.json`：较早的LP64测试侧类型适配，21组通过但保留3条原invSqrt的long宽度警告；不能用它验证该函数的ARM数值。
- `isolated-dependency-manifest.txt`：只下载并解到独立sysroot的5份依赖deb及SHA，没有安装/升级系统包或移除aarch64编译器。

原始失败、x87精度差异和重跑方式见 [host_portable说明](../../lower-machine/04balance_firmware_review/tests/host_portable/README.md)。终端三平台1.8.1及ARM性能失败见 [terminal181-validation.json](../20261219/terminal181-validation.json)；新缓存隔离构建见 [host-bootstrap-release.json](../20261219/host-bootstrap-release.json)。

根 `release.json` 是整个版本的成品SHA/平台状态索引。F11、完整CUDA/ARM固件与官方环境依旧是待验范围；没有新增发弹或命中率成绩。

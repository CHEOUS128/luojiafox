# Linux x86_64 宿主回归

## 优先使用 ILP32 / SSE

后续验证补上了不替换任何固件类型的32位入口：

```sh
python3 tests/host_portable/run_ilp32.py --cc gcc --out /tmp/luojiafox-ilp32-result.json
```

它执行原有全部 `tests/run.py` 宿主用例，使用 `-m32 -msse2 -mfpmath=sse -fexcess-precision=standard`，先实测 `pointer=4,long=4,int64=8,FLT_EVAL_METHOD=0`。原 `firmware_types.h` 不改也不屏蔽。Ubuntu22.04.5 / GCC11.4实际21个PASS组通过、0警告，包括完整控制/行为/声音/内存和UART测试。只是x86的ILP32测试，不是ARM固件构建。

本机原先缺32位开发头。普通安装模拟会拉入 `gcc-multilib` 并移除aarch64交叉工具，未执行；去掉Recommends后的安装因旧索引404失败，也未安装；更新索引后模拟又会升级26个基础库，因此仍未执行系统安装。最终只用 `apt-get download` 下载5份开发/运行包，`dpkg-deb -x` 解到独立目录，没有升级系统包，aarch64与native GCC版本均保留。

在Ubuntu22.04默认GCC11上，可按同样方式建立隔离sysroot（需要已有32位运行时支持，本机 `/lib/ld-linux.so.2` 已存在）：

```sh
work=$(mktemp -d /tmp/luojiafox-ilp32-deps-XXXXXX)
mkdir "$work/debs" "$work/sysroot"
cd "$work/debs"
apt-get download libc6-dev-i386 lib32gcc-11-dev libc6-i386 lib32gcc-s1 libc6-dev
for package in ./*.deb; do dpkg-deb -x "$package" "$work/sysroot"; done
# 回到固件根目录，再运行：
python3 tests/host_portable/run_ilp32.py --cc gcc --sysroot "$work/sysroot" --out "$work/result.json"
```

若GCC不是11，开发包版本需与编译器对应。入口会核对库目录并用真实32位编译/执行探针，缺依赖时直接失败，不跳过测试。

还有一次应保留的失败：仅用GCC默认 `-m32` 的x87扩展精度，原 `control.c:784` 对 `.12f` 的精确比较失败。显式SSE声明精度后，ABI/精度探针与完整21组全部通过；没有修改断言、控制算法或把失败项目去掉。下面的LP64方案与警告仍保留为早期独立证据，不与ILP32批次混计。

## 早期显式 LP64 适配

这个入口只在测试侧适配 Linux LP64 的整数类型，不修改生产源码、不构建 ARM 固件，也不连接设备。

原上游入口仍是 `python3 tests/run.py --cc gcc`。2026-12-19 在 Ubuntu 22.04.5 / GCC 11.4.0 实际执行，独立头文件、UI 类型、内存池通过；随后 sound 测试因 `firmware_types.h` 的 `int64_t=long long` 与 Linux `stdint.h` 的 `int64_t=long` 重复定义冲突失败。原头文件保持不变。

从固件根目录明确使用此测试入口：

```sh
python3 tests/host_portable/run.py --cc gcc --out /tmp/luojiafox-host-result.json
```

它临时创建 GCC/Clang 包装器，强制包含 `linux_types.h`，再执行原 `tests/run.py` 的全部宿主用例。适配头使用宿主标准 `stdint.h`，检查8/16/32/64位宽度，补回 `bool_t/fp32/fp64`，不改任何控制算法，不跳过失败项目。`--foundation-only` 只运行原基础组件范围。结果保留原测试的退出码、PASS组和警告。

在上述 Ubuntu 环境，适配后全部既有宿主用例通过：基础头文件、UI打包、内存池10000次操作、声音逻辑、模块依赖、车型配置、控制/行为/独立控制器、52B与8B板间收帧、272采样/2712ms起立轨迹导出。

仍需保留一个 LP64 边界：原 `user_lib.c` 的 `invSqrt` 将 `float*` 转成 `long*`，ARM上 `long` 为4B，Linux LP64上为8B。GCC的越界警告没有被关闭；上述测试不证明该函数或ARM ABI已经通过。没有用测试适配去修改或“修复”轮腿本体。

完整固件当前要求 ARM Compiler 6（`armclang/armar/armlink/armasm/fromelf`），因为工程使用 ARMASM 启动文件、armlink scatter、现成 ARM 库。2026-12-19 已找到 Windows VS 自带 Ninja 1.12.1，并显式配置两板；两板仍因缺 `armclang` 失败。Windows/Ubuntu均未发现上述ARM工具。不要把这些宿主回归写成固件已链接、已烧录或已通过官方联调。

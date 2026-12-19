# 2026-12-19 本机验证索引

本目录是一个汇总入口；所有测试源码仍在对应模块，详细解释见 [开发记录](../../开发记录.md)。0 次新增发弹、0 次训练、未连接官方环境。

| 材料 | 用途 |
| --- | --- |
| `delivery-validation.json` | 本机交付状态、旧游戏/终端成品字节保留、历史 PDF 旧页保留检查 |
| `host-result.json` | 实际上位机 Target/Planner/TinyMPC/参考/协议9579检查 |
| `video-v3-result.json` | 真正运行 2027 VideoSender/libx264 的最终独立轮，含额外过龄和 IDR 恢复测试 |
| `typed-encoder-v3.bin` | 最终150个309B外帧，46350B，SHA34437d232baae38b698e6c7b2fee9190f1e23a22f02ea8697c5f8f16ac73c3e9 |
| `forward-replay-v3.json` | 上述同 SHA 输入经过实际 mux/forward 源码的64B/1B两轮宿主回放，DMA/IRQ为替身 |
| `transport-result.json` | 42个终端组包、会话、年龄和显示平滑合同场景 |
| `encoder-dependency-source.txt` | 外部测试用 FFmpeg full-shared 来源、许可证和发布包 SHA；没有随库分发依赖 |
| `typed-encoder-smoke-v2.bin` | 早期155包 smoke，SHA7dcc2754504bace99b6cd3b0412ef3a01f59309b9e862acaea694213644903a1，与v3分开计数 |

v3 包的图像是合成测试输入，参考73%是明确的传输样例值，用于核对“哪个分数属于哪一帧”。真实核心参考公式另由9579和432对照验证。这些视频结果不表示识别、跟踪或命中率达到73%。

终端 `video_worker_test.exe <v3文件> --typed-sender` 实际解出64完整帧，源帧号与参考分通过PTS对应；65源帧号中的末尾未收齐AU被直接丢弃。过龄/超限额外试验的27包不追加进这150包主记录，不将试验重复统计。

下位机原34项传输测试的完整用例和源码指纹位于 [video-forward-validation-20261219.json](../../lower-machine/04balance_firmware_review/docs/video-forward-validation-20261219.json)，包含旧smoke与最终v3两批的独立摘要。不是整固件或板上时序验收。

终端真实 ImGui draw32场景与5项针对性CTest通过；原生F11被自动审批阻止，仍待人工验收。已有Windows/Linux1.8.0成品保留，本机候选程序与源码可重建；没有把候选自动发布为新版本。

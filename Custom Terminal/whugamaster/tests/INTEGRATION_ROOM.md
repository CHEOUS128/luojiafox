# 可选正式入口测试房

`build-integration-room.cmd` 只把 `IntegrationRoom.cs` 编译为游戏根目录的 `whugamaster.integration-test.exe`。它通过反射加载同目录当前 `whugamaster.next.exe`，不修改或重建生产源码。

- 固定地址：`http://127.0.0.1:47929/`。端口被占用时拒绝启动，不复用或结束占用进程。
- 使用真实 RoomServer、Game、前端及碰撞。测试平地仅包含地板，后端 terrain 与 `/arena/light.mesh` 返回同一份 mesh。
- 蓝方 bot 预先入座；浏览器加入红方。每轮首次进入 playing 时红方位于米制 `(-3,0)`，蓝方 `(1,0)`，地面 Y=0。红镜头 yaw=0、控制 pitch=5°，对应水平光轴；蓝方 bodyYaw=π。
- 每轮首次位置通过仅此测试 Game 的 clock 包装在状态序列化前设置，实际计时继续用原时钟。同一轮内不重复重置红方视角或位置，正常死亡/复活遵循原 Game。
- 两个已入座席位由本进程持续 State 保活。bot 不发射；红方由浏览器真实输入，R 与手动发射都走生产前端。

`integration-bot-mode.txt` 可写入 `stationary`、`moving` 或 `spinning`。moving 的 bot 横向位置为振幅 0.5 米、周期 6 秒的正弦；spinning 使用原 Game 的底盘旋转。这只是已知测试场景，不会把敌方真值加入观察 worker 输入。

`integration-room-events.jsonl` 每秒记录两席血量、位置、镜头 pitch/yaw、输入序号、按键与 fire 状态。`integration-room-status.json` 记录地址、PID 和实际加载 EXE 哈希。

运行 `whugamaster.integration-test.exe --self-test` 可在内存验证第一、第二轮布置及同轮内保留镜头，不打开端口。正常运行不自动打开浏览器。创建 `tests/integration-room.stop` 可让测试进程释放房间并退出；下次启动前移除此停止文件。

#include <fmt/core.h>
#include <iostream>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <thread>
#include <map>
#include <nlohmann/json.hpp>
#include <opencv2/opencv.hpp>

#include "io/camera.hpp"
#include "io/gimbal/gimbal.hpp"
#include "io/video_sender/video_sender.hpp"
#include "io/video_sender/cw_tx_worker.hpp"
#include "tools/yaml.hpp"
#include "tasks/auto_aim/planner/planner.hpp"
#include "tasks/auto_aim/solver.hpp"
#include "tasks/auto_aim/tracker.hpp"
#include "tasks/auto_aim/aim_reference.hpp"
#include "tasks/auto_aim/yolo.hpp"
#include "tools/exiter.hpp"
#include "tools/img_tools.hpp"
#include "tools/logger.hpp"
#include "tools/math_tools.hpp"
#include "tools/plotter.hpp"

const std::string keys =
  "{help h usage ? |                   | 输出命令行参数说明 }"
  "{@config-path   | configs/demo.yaml | yaml配置文件路径}"
  "{video-fps vf   | -1                | 覆盖 video_fps（<=0 用 yaml 的值）}"
  "{video-width vw | -1                | 覆盖 video_width（<=0 用 yaml）}"
  "{video-height vh | -1               | 覆盖 video_height（<=0 用 yaml）}"
  "{cw-profile | | cw-trial-20261109-r2: baseline smooth detail detail-aq0 quality (explicit opt-in)}"
  "{video-crop vc  | -1                | 覆盖 video_crop_size（<=0 用 yaml）}";

int main(int argc, char * argv[])
{
    // -------------------- 参数读取 --------------------
    cv::CommandLineParser cli(argc, argv, keys);
    if (cli.has("help")) {
        cli.printMessage();
        return 0;
    }
    auto config_path = cli.get<std::string>(0);
    const auto cw_profile = cli.get<std::string>("cw-profile");
    if (!cw_profile.empty() && !io::cw::valid_profile(cw_profile)) {
      std::cerr << "Unknown --cw-profile: " << cw_profile << std::endl; return 2;
    }

    tools::Plotter plotter;
    tools::Exiter exiter;

    // -------------------- 模块初始化 --------------------
    io::Camera camera(config_path);  // 工业相机
    auto_aim::YOLO yolo(config_path);
    auto_aim::Solver solver(config_path);
    auto_aim::Tracker tracker(config_path, solver);
    auto_aim::Planner planner(config_path);
    io::Gimbal gimbal(config_path);  // 串口通信对象
    auto runtime_yaml = tools::load(config_path);
    const double ref_small_width = runtime_yaml["aim_reference_small_width"] ? runtime_yaml["aim_reference_small_width"].as<double>() : .135;
    const double ref_big_width = runtime_yaml["aim_reference_big_width"] ? runtime_yaml["aim_reference_big_width"].as<double>() : .230;
    const double ref_height = runtime_yaml["aim_reference_height"] ? runtime_yaml["aim_reference_height"].as<double>() : .056;

    // ---- 视频发送（第二视角：工业相机画面 → 0x0310 → 下位机 → 图传）----
    std::optional<io::VideoSender> video_sender;
    {
        auto cfg_yaml = tools::load(config_path);
        const bool video_enable = cfg_yaml["video_send_enable"]
                                    ? cfg_yaml["video_send_enable"].as<bool>() : false;
        if (video_enable || !cw_profile.empty()) {
            io::VideoSenderConfig vs_cfg;
            vs_cfg.typed_payload = cw_profile.empty() && (!cfg_yaml["video_typed_payload"] || cfg_yaml["video_typed_payload"].as<bool>());
            if (cfg_yaml["video_width"])      vs_cfg.width = cfg_yaml["video_width"].as<int>();
            if (cfg_yaml["video_height"])     vs_cfg.height = cfg_yaml["video_height"].as<int>();
            if (cfg_yaml["video_fps"])        vs_cfg.fps = cfg_yaml["video_fps"].as<double>();
            if (cfg_yaml["video_bitrate_kbps"]) vs_cfg.bitrate_kbps = cfg_yaml["video_bitrate_kbps"].as<int>();
            if (cfg_yaml["video_crop_size"])  vs_cfg.crop_size = cfg_yaml["video_crop_size"].as<int>();
            if (cfg_yaml["video_x264_preset"]) vs_cfg.x264_preset = cfg_yaml["video_x264_preset"].as<std::string>();
            if (cfg_yaml["video_keep_aspect"]) vs_cfg.keep_aspect = cfg_yaml["video_keep_aspect"].as<bool>();
            if (cfg_yaml["video_sharpen"])     vs_cfg.sharpen = cfg_yaml["video_sharpen"].as<double>();
            if (cfg_yaml["video_send_rate_hz"]) vs_cfg.send_rate_hz = cfg_yaml["video_send_rate_hz"].as<double>();
            if (cfg_yaml["video_single_packet"]) vs_cfg.single_packet = cfg_yaml["video_single_packet"].as<bool>();
            if (cfg_yaml["video_max_frame_bytes"]) vs_cfg.max_frame_bytes = cfg_yaml["video_max_frame_bytes"].as<int>();
            // ---- 2026-10-28 画质版：I+P + 一帧拆多包 ----
            if (cfg_yaml["video_large_frame"]) vs_cfg.large_frame = cfg_yaml["video_large_frame"].as<bool>();
            if (cfg_yaml["video_gop"])         vs_cfg.gop = cfg_yaml["video_gop"].as<int>();
            if (cfg_yaml["video_max_frame_packets"]) vs_cfg.max_frame_packets = cfg_yaml["video_max_frame_packets"].as<int>();
            if (cfg_yaml["video_gray"])        vs_cfg.gray = cfg_yaml["video_gray"].as<bool>();
            // 大帧模式下 single_packet 必须让路：yaml 里两个都是 true 会直接抛异常，
            // 这里强制关掉单包模式，避免「改了 yaml 但忘了关旧开关」导致起不来。
            if (vs_cfg.large_frame) vs_cfg.single_packet = false;
            // 命令行覆盖（做 A/B 时不用改 yaml）
            const auto cli_fps = cli.get<double>("video-fps");
            const auto cli_w = cli.get<int>("video-width");
            const auto cli_h = cli.get<int>("video-height");
            const auto cli_c = cli.get<int>("video-crop");
            if (cli_fps > 0.0) vs_cfg.fps = cli_fps;
            if (cli_w > 0)     vs_cfg.width = cli_w;
            if (cli_h > 0)     vs_cfg.height = cli_h;
            if (cli_c > 0)     vs_cfg.crop_size = cli_c;
            if (!cw_profile.empty()) io::cw::apply(vs_cfg, cw_profile);
            video_sender.emplace(vs_cfg);
            tools::logger()->info("[VideoSender] 已启用（{}x{} @{:.0f}fps {}kbps preset={} keep_aspect={} sharpen={} 单包={} 大帧={} GOP={} 灰度={} crop={}）",
                                  vs_cfg.width, vs_cfg.height, vs_cfg.fps, vs_cfg.bitrate_kbps,
                                  vs_cfg.x264_preset, vs_cfg.keep_aspect, vs_cfg.sharpen,
                                  vs_cfg.single_packet ? "是" : "否",
                                  vs_cfg.large_frame ? "是" : "否",
                                  vs_cfg.gop,
                                  vs_cfg.gray ? "是" : "否",
                                  vs_cfg.crop_size);
        } else {
            tools::logger()->info("[VideoSender] 未启用（配置 video_send_enable: false）");
        }
    }

    std::unique_ptr<io::cw::TxWorker> cw_tx;
    if (!cw_profile.empty()) {
      gimbal.enable_trial_video();
      cw_tx = std::make_unique<io::cw::TxWorker>(
        [&] { return video_sender->take_trial_frame(); },
        [&](const auto& packet) { return gimbal.try_send_trial_video(packet); },
        [&] { gimbal.service_trial_video(); });
    }

    cv::Mat img;
    std::map<std::uint64_t, cv::Mat> captured_images;
    const auto process_session = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
    std::uint32_t tracking_generation = 0;
    bool was_tracking = false;
    double fps = 0.0;
    auto last_frame_time = std::chrono::steady_clock::now();
    int frame_count = 0;
    std::uint64_t capture_frame_id = 0;  // independent of the FPS counter
    constexpr double fps_update_interval = 1.0;
    constexpr int kVideoPacketsPerCycle = 16;  // 每主循环最多发的视频包数（兜底）

    // ---- [诊断 2026-10-23] 主循环看门狗 ----
    // 日志是按 system_clock 打的，而帧率是按 steady_clock 算的，两者一旦对不上
    // （例如机器从休眠恢复），日志会出现“好几秒一跳”甚至“时间倒着走”的假象。
    // 这里每秒记录一次主循环的单调时钟心跳，并在卡住时明确说出卡在哪个环节。
    // 它只读 atomic，自身开销可以忽略；排查完可以整段删掉。
    struct LoopWatchdog
    {
      std::atomic<std::chrono::steady_clock::time_point> beat{std::chrono::steady_clock::now()};
      std::atomic<int> stage{0};  // 1=等相机图 2=等云台数据 3=自瞄检测/跟踪
      std::atomic<long long> count{0};
      std::atomic<bool> stop{false};
    };
    auto wd = std::make_shared<LoopWatchdog>();
    std::thread watchdog([wd] {
      auto last_beat = wd->beat.load();
      int stuck_seconds = 0;
      while (!wd->stop.load()) {
        for (int i = 0; i < 10 && !wd->stop.load(); ++i)
          std::this_thread::sleep_for(std::chrono::milliseconds(100));
        if (wd->stop.load()) break;
        const auto beat = wd->beat.load();
        if (beat != last_beat) {
          last_beat = beat;
          stuck_seconds = 0;
          continue;
        }
        ++stuck_seconds;
        if (stuck_seconds < 3) continue;
        const int stage = wd->stage.load();
        const char * where = "未知位置";
        if (stage == 1) where = "等相机出图（camera.read）";
        else if (stage == 2) where = "等云台数据（gimbal.q：下位机串口没数据/在重连）";
        else if (stage == 3) where = "自瞄检测/跟踪（yolo.detect / tracker.track）";
        tools::logger()->warn(
          "[看门狗] 主循环已连续 {} 秒没有走完一轮，当前卡在：{}。已完成 {} 轮。"
          "（视频发送发不出帧就是这个原因，不是图传的问题）",
          stuck_seconds, where, wd->count.load());
      }
    });

    // -------------------- 主循环 --------------------
    while (!exiter.exit()) {
        if (gimbal.transport_failed()) {
          tools::logger()->error("[SP/Video] transport failed; stopping; restart after checking link"); break;
        }
        if (cw_tx && cw_tx->failed()) {
          tools::logger()->error("[CW] transmit worker failed; stopping trial"); break;
        }
        auto frame_start = std::chrono::steady_clock::now();
        wd->stage = 1;
        camera.read(img, frame_start);  // 读取图像和时间戳
        if (img.empty()) break;

        // -------------------- 云台状态 --------------------
        wd->stage = 2;
        Eigen::Quaterniond gimbal_q = gimbal.q(frame_start);
        // The Solver orientation is set from the completed detection slot below.
        auto gs = gimbal.state();

        // -------------------- 自瞄核心 --------------------
        wd->stage = 3;
        captured_images[capture_frame_id+1] = img.clone();
        while (captured_images.size()>8) captured_images.erase(captured_images.begin());
        auto detection = yolo.detect_stamped(
            img, auto_aim::FrameStamp{++capture_frame_id, frame_start, gimbal_q});
        std::optional<auto_aim::Target> target = std::nullopt;
        if (detection) {
            // All three originate from the same completed GPU/image slot.
            // No current-frame pose or inferred frame_count-1 is substituted.
            solver.set_R_gimbal2world(detection->stamp.pose_at_capture);
            auto targets = tracker.track(detection->armors, detection->stamp.capture_time);
            if (!targets.empty()) target = targets.front();
        }
        // Warmup or failed submission has no completed observation. It is not
        // passed to Tracker as a fake empty frame at the current timestamp.

        // 使用下位机发送的弹速作为最终弹速，并启用 Planner(MPC) 输出
        const auto decision_orientation = gimbal.latest_orientation(); // no queue consume or wait
        const auto decision_time = std::chrono::steady_clock::now();
        const bool orientation_fresh = decision_orientation &&
            std::chrono::duration<double>(decision_time-decision_orientation->received).count() >= 0 &&
            std::chrono::duration<double>(decision_time-decision_orientation->received).count() <= .2;
        auto plan = detection ? planner.plan_at(target, gs.bullet_speed,
            detection->stamp.capture_time, decision_time) : auto_aim::Plan{false};
        const bool tracking_now = detection && target && tracker.state()=="tracking";
        if (tracking_now && !was_tracking) ++tracking_generation;
        was_tracking=tracking_now;

        // -------------------- 串口发送控制命令 --------------------
        gimbal.send(
            plan.control,
            plan.fire,
            plan.yaw,
            plan.yaw_vel,
            plan.yaw_acc,
            plan.pitch,
            plan.pitch_vel,
            plan.pitch_acc);

        // ---- 视频帧：工业相机画面 → 0x0310 → 同一条串口 ----
        // 发送节奏：VideoSender 内部按 40Hz 节拍出包（平均每轮主循环约 0.5 个包）。
        //   每轮最多发 kVideoPacketsPerCycle 个包作为兜底，串口写失败就丢弃剩余包，
        //   保证自瞄主循环（云台控制）永远不被图传拖慢。
        if (video_sender.has_value() && detection) {
            const auto image = captured_images.find(detection->stamp.frame_id);
            if (image == captured_images.end()) continue; // never silently pair another frame
            const auto ts_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
              detection->stamp.capture_time.time_since_epoch()).count();
            io::aim_wire::Header meta;
            meta.session=process_session;meta.frame_id=detection->stamp.frame_id;
            meta.capture_ns=static_cast<std::uint64_t>(ts_ns);
            meta.basis_ns=decision_orientation ? std::min(meta.capture_ns,
                static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(decision_orientation->received.time_since_epoch()).count())) : 0;
            meta.generation=tracking_generation;
            // Target/Planner live in the Solver IMU-world frame. Use the same
            // calibrated rotation for current sight, never mix relative motor yaw.
            solver.set_R_gimbal2world(decision_orientation ? decision_orientation->q : gimbal_q);
            const auto sight=tools::eulers(solver.R_gimbal2world(),2,1,0);
            meta=auto_aim::reference_header(target,plan,tracking_now&&orientation_fresh,sight[0],sight[1],
                ref_small_width,ref_big_width,ref_height,meta);
            if(!orientation_fresh)meta.reason=io::aim_wire::stale;
            int budget = kVideoPacketsPerCycle;
            for (auto & frame : video_sender->feed(image->second, ts_ns, meta)) {
                if (budget-- <= 0) {
                    tools::logger()->warn("[VideoSender] 单周期包数超预算，丢弃剩余视频包");
                    break;
                }
                if (!gimbal.try_send_raw(frame.data(), frame.size())) {
                    video_sender->request_keyframe();
                    tools::logger()->warn("[VideoSender] 串口写失败，丢弃剩余视频包");
                    break;
                }
            }
        }

        // -------------------- 帧率计算 --------------------
        auto frame_end = std::chrono::steady_clock::now();
        wd->stage = 0;
        wd->beat = frame_end;
        ++wd->count;
        frame_count++;
        double elapsed_time = tools::delta_time(frame_end, last_frame_time);

        if (elapsed_time >= fps_update_interval) {
            fps = frame_count / elapsed_time;
            frame_count = 0;
            last_frame_time = frame_end;
            tools::logger()->info(
              "Current FPS: {:.1f}, Bullet Speed: {:.2f}, Tracker State: {}",
              fps,
              gs.bullet_speed,
              tracker.state());
            // 串口写统计：视频帧只有真的整帧写进 USB 才算成功。
            // short 在涨 = USB CDC 缓冲来不及排空（以前这里被静默当成成功）。
            static io::Gimbal::SerialStats last_ss;
            const auto ss = gimbal.serial_stats();
            tools::logger()->info(
              "[Serial] 控制帧 完整 {} 短写 {} 重发 {} | 视频帧 完整 {} 短写 {} 跨轮 {} 失败 {}",
              ss.ctrl_ok - last_ss.ctrl_ok,
              ss.ctrl_short - last_ss.ctrl_short,
              ss.ctrl_resync - last_ss.ctrl_resync,
              ss.video_ok - last_ss.video_ok,
              ss.video_short - last_ss.video_short,
              ss.video_stall - last_ss.video_stall,
              ss.video_fail - last_ss.video_fail);
            last_ss = ss;
        }

    //     // -------------------- 可视化 --------------------
    //     Eigen::Vector3d euler_deg = tools::eulers(gimbal_q.toRotationMatrix(), 2, 1, 0) * 57.3;

    //     cv::Scalar state_color;
    //     std::string tracker_state = tracker.state();
    //     if (tracker_state == "tracking") state_color = {0, 255, 0};
    //     else if (tracker_state == "temp_lost") state_color = {0, 255, 255};
    //     else if (tracker_state == "detecting") state_color = {255, 255, 0};
    //     else state_color = {0, 0, 255};

    //     tools::draw_text(img, fmt::format("State: {}", tracker_state), {10, 30}, state_color);
    //     tools::draw_text(
    //       img,
    //       fmt::format("gimbal yaw:{:.2f}, pitch:{:.2f}", euler_deg[0], euler_deg[2]),
    //       {10, 60},
    //       {255, 255, 255});
    //     tools::draw_text(
    //       img,
    //       fmt::format("bullet speed:{:.2f} m/s", gs.bullet_speed),
    //       {10, 90},
    //       {255, 255, 255});
    //     tools::draw_text(
    //       img,
    //       fmt::format(
    //         "plan yaw:{:.2f}, pitch:{:.2f}, fire:{}, control:{}",
    //         plan.yaw * 57.3,
    //         plan.pitch * 57.3,
    //         plan.fire,
    //         plan.control),
    //       {10, 120},
    //       {154, 50, 205});
    //     tools::draw_text(
    //       img,
    //       fmt::format(
    //         "plan yaw_vel:{:.2f}, yaw_acc:{:.2f}, pitch_vel:{:.2f}, pitch_acc:{:.2f}",
    //         plan.yaw_vel,
    //         plan.yaw_acc,
    //         plan.pitch_vel,
    //         plan.pitch_acc),
    //       {10, 150},
    //       {154, 50, 205});

    //     // -------------------- 绘图 --------------------
    //     nlohmann::json data;
    //     data["gimbal_yaw"] = euler_deg[0];
    //     data["plan_yaw"] = plan.yaw * 57.3;
    //     data["plan_yaw_vel"] = plan.yaw_vel;
    //     data["plan_yaw_acc"] = plan.yaw_acc;
    //     data["fire"] = plan.fire;
    //     data["gimbal_pitch"] = euler_deg[2];
    //     data["plan_pitch"] = plan.pitch * 57.3;
    //     data["plan_pitch_vel"] = plan.pitch_vel;
    //     data["plan_pitch_acc"] = plan.pitch_acc;
    //     data["track_state"] = tracker_state;
    //     data["control"] = plan.control;
    //     data["bullet_speed"] = gs.bullet_speed;

    //     plotter.plot(data);

    //     cv::resize(img, img, {}, 0.5, 0.5);
    //     cv::imshow("reprojection", img);
    //     if (cv::waitKey(1) == 'q') break;
    }

    bool cw_failed = false;
    if (cw_tx) {
      cw_tx->stop();
      if (cw_tx->failed()) { cw_failed = true; tools::logger()->error("[CW] transmit worker failed; trial invalid"); }
      if (!gimbal.finish_trial_video()) { cw_failed = true; tools::logger()->error("[CW] serial incomplete at exit; trial invalid"); }
    }
    wd->stop = true;
    if (watchdog.joinable()) watchdog.join();
    return cw_failed ? 2 : 0;
}

#pragma once

#include <pch.h>
#include "app/application_types.h"
#include "app/hud_changes.h"
#include "custom_control_payload.h"
#include "io/mqtt_client.h"
#include "panel/teammate_panel.h"

namespace luojiamaster { struct DisplaySeats; }

struct LogEntry {
    char time[9];
    std::string text;
    int type;// 0: INFO, 1: WARNING, 2: ERROR
    uint64_t sequence = 0;
    std::chrono::steady_clock::time_point recorded{};
    unsigned repeats = 1;
};

struct RobotStatus {
    uint32_t health = 0;
    uint32_t max_health = 0;
    int32_t bullets = 0;
};

struct MapPosition {
    int id;
    float x;
    float y;
};

struct BuffWithTimestamp {
    Buff buff;
    std::chrono::steady_clock::time_point update_time;
};

struct TimedMatchNotice {
    std::string text;
    std::chrono::steady_clock::time_point until;
};

struct ReturnedPreference {
    uint32_t value = 0;
    std::chrono::steady_clock::time_point received_at;
};

struct State {
    RoboGo::app::Competition competition = RoboGo::app::Competition::Ul2027;
    bool test_match_signal_paused = false;
    bool clean_peer_video = false;
    bool awaiting_clock_recovery = false;
    uint64_t round_generation = 0;
    RoboGo::app::HudChanges hud_changes;
    // Last successfully presented image per source, on the local monotonic clock.
    std::chrono::steady_clock::time_point official_image_at{}, industrial_image_at{};
    struct PeerImageStatus {
        std::string name;
        std::chrono::steady_clock::time_point image_at{};
        bool connected = false;
        bool seen = false, was_live = false;
        std::chrono::steady_clock::time_point recovered_until{};
    };
    std::array<PeerImageStatus,3> peer_images{};
    struct UlRosterEvidence {
        bool heavy_at_450 = false;
        bool infantry_at_350 = false;
    };
    std::array<UlRosterEvidence, 2> ul_roster_caps{}; // red, blue; reset on a new round
    std::optional<GameStatus> game_status;
    std::chrono::steady_clock::time_point cup_clock_received_at{};
    std::optional<TimedMatchNotice> match_notice;
    std::optional<TimedMatchNotice> video_source_notice;
    // Global Event 15 identifies a result, without a team or robot ID.
    std::optional<uint8_t> cup_last_assembly_result;
    std::optional<GlobalUnitStatus> global_unit_status;
    std::chrono::steady_clock::time_point units_received_at{};
    std::array<std::chrono::steady_clock::time_point,4> cup_owner_changed_at{};
    std::optional<GlobalLogisticsStatus> global_logistics_status;
    std::optional<GlobalSpecialMechanism> global_special_mechanism;
    std::chrono::steady_clock::time_point cup_mechanism_at{};
    std::optional<RobotInjuryStat> robot_injury_stat;
    std::optional<RobotRespawnStatus> robot_respawn_status;
    std::optional<RobotStaticStatus> robot_static_status;
    std::optional<RobotDynamicStatus> robot_dynamic_status;
    std::chrono::steady_clock::time_point body_received_at{};
    bool seat_confirmed = false;
    bool loopback_source = false;
    int mismatched_seat = 0, requested_seat = 0;
    std::optional<RobotModuleStatus> robot_module_status;
    std::chrono::steady_clock::time_point modules_received_at{};
    std::optional<RobotPosition> robot_position;
    std::vector<BuffWithTimestamp> active_buffs;
    std::optional<RobotPathPlanInfo> robot_path_plan_info;
    std::optional<MapClickInfo> map_click_info;
    std::optional<RadarInfoToClient> radar_info_to_client;
    std::chrono::steady_clock::time_point radar_received_at{};
    std::chrono::steady_clock::time_point display_blocked_until{};
    uint32_t display_penalty_count = 0;
    std::optional<TechCoreMotionStateSync> tech_core_motion_state_sync;
    std::chrono::steady_clock::time_point cup_core_received_at{};
    std::optional<RobotPerformanceSelectionSync> robot_performance_selection_sync;
    std::optional<ReturnedPreference> shooter_return, chassis_return, sentry_return;
    std::chrono::steady_clock::time_point last_received_robot_performance_selection_sync;
    std::optional<DeployModeStatusSync> deploy_mode_status_sync;
    std::optional<RuneStatusSync> rune_status_sync;
    std::optional<SentryStatusSync> sentry_status_sync;
    std::optional<DartSelectTargetStatusSync> dart_select_target_status_sync;
    std::optional<SentryCtrlResult> sentry_ctrl_result;
    std::optional<AirSupportStatusSync> air_support_status_sync;
    AirSupportCustomControlState air_support_custom_control;
    std::optional<std::chrono::steady_clock::time_point> last_custom_control_publish_time;

    // 自定义状态
    std::optional<float> aim_reference_percent; // display only, never an input decision
    bool auto_aim = false;
    bool gyro = false;

    // 机器人状态：英雄，工程，步兵x3，无人机，哨兵，飞镖，雷达
    RobotStatus red_robots[9];
    RobotStatus blue_robots[9];

    // 日志
    uint64_t next_log_sequence = 1;
    std::vector<LogEntry> vehicle_logs;
    std::vector<LogEntry> system_logs;
};

using CustomByteBlockPacketHandler = std::function<void(std::span<const uint8_t> packet_bytes)>;

inline constexpr auto kUdpVideoFallbackTimeout = std::chrono::milliseconds(250);

// 「主画面偏好 = 自定义流」时的两档超时。
// 自定义流是 4.8 帧/秒、且在比赛链路里会成段丢包（实测：有键鼠输入的时段里
// 自定义流也只有 44% 的时间「可显示」，断口中位数 2.9 秒）。按 1 秒判死会让
// 主画面在 UDP 和自定义流之间来回抢，官方图传跟着一闪一闪。
//   - 双画面模式：超过 kCustomVideoLiveTimeout 没新帧就只把这一格标成不可用；
//   - 主画面模式：超过 kCustomVideoFallbackTimeout 才把主画面让给 UDP。
// 2026-10-25 实测（会话 20261025_192645_687）：链路平均 2 包/秒，但包间隔
// 经常到 1.0~1.8 秒（custom_ago 观测值 1035/1068/1122/1755 ms）。原来 1 秒判死，
// 小窗会整格闪掉，看着就像「一闪就没」。这里只放宽显示保持时间，不碰接收/解码/渲染。
inline constexpr auto kCustomVideoLiveTimeout = std::chrono::milliseconds(3000);
inline constexpr auto kCustomVideoFallbackTimeout = std::chrono::milliseconds(5000);

// 队友画面的三档时间（只影响显示，不影响接收/解码）。
//   在线   —— 1 秒内有过新帧，正常显示
//   掉线   —— 5 秒内有过帧，画面冻住、标题条变红提示，但不清屏
//   无画面 —— 超过 5 秒，显示「无信号」占位
inline constexpr auto kTeammateVideoLiveTimeout = std::chrono::milliseconds(1000);
inline constexpr auto kTeammateVideoOfflineTimeout = std::chrono::milliseconds(5000);

State CreateInitialState();

// 本帧的界面操作交由 application.cpp 更新。
struct MainWindowActions {
    bool toggle_udp_video_inversion = false;  // 按 I / 点翻转按钮：切换官方 UDP 画面 180°
    bool return_to_events = false;
    bool close_menu = false;
    bool open_menu = false;
    bool toggle_main_video = false;
    int teammate_slot_clicked = -1;           // 左键在队友总览选中的槽位
    int commander_team = -1;                  // 本地观看席，0 红、1 蓝；无机器人身份
    unsigned map_drawn_mask = 0;              // Source slots actually drawn by the overview or local map
    int toggle_replay_feed = -1;              // Test recordings only
    bool toggle_match_signal = false;         // Local scoreboard reception only
    bool toggle_peer_style = false;
};

namespace luojiamaster { struct PingUi; }
struct CupMapReplay;
MainWindowActions ShowMainWindow(const State &state,
                                 RoboGo::io::MqttClient &mqtt_client,
                                 ImTextureRef video_texture_ref,
                                 const ImVec2 &video_size,
                                 ImTextureRef custom_video_texture_ref,
                                 const ImVec2 &custom_video_size,
                                 bool using_custom_video_as_main,
                                 bool prefer_custom_video_as_main,
                                 bool udp_video_display_ready,
                                 bool custom_video_display_ready,
                                 bool custom_video_hold_as_main,
                                 bool udp_video_inverted,
                                 ImTextureRef mini_map_texture_ref,
                                 const ImVec2 &mini_map_texture_size,
                                 const TeammateViewState &teammate_view, bool local_trial, bool alliance_menu_open,
                                 bool map_open = false, CupMapReplay* cup_map = nullptr,
                                 luojiamaster::DisplaySeats *displays = nullptr,
                                 luojiamaster::PingUi* pings = nullptr);

void UpdateState(State &state);

void PublishCustomControlIfDue(State &state, RoboGo::io::MqttClient &mqtt_client);

// 处理从 MQTT 收到的裁判系统/模拟器消息：
// 按 topic 解析对应 protobuf，刷新 UI 状态，必要时生成系统日志或透传自定义字节块。
void HandleMqttMessage(State &state,
                       RoboGo::io::MqttClient &mqtt_client,
                       const std::string &topic,
                       const std::string &payload,
                       const CustomByteBlockPacketHandler &custom_byte_block_packet_handler = {},
                       std::chrono::steady_clock::time_point received_at = std::chrono::steady_clock::now());

void AppendVehicleLog(State &state, int type, const std::string &text);

void AppendSystemLog(State &state, int type, const std::string &text);

std::string GetRobotName(const std::string &robot_id);

const char *GetAirSupportStatusName(uint32_t airsupport_status);

const char *GetAirSupportShooterStatusName(uint32_t shooter_status);

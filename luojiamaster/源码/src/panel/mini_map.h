#pragma once

#include "main_window.h"
#include "io/mqtt_client.h"

void ShowMiniMap(const State &state,
                 RoboGo::io::MqttClient &mqtt_client,
                 ImTextureRef mini_map_texture_ref,
                 const ImVec2 &mini_map_texture_size, CupMapReplay* local_replay = nullptr);

void ShowAllianceVenueMap(ImTextureRef texture, const ImVec2 &size, bool blue, luojiamaster::PingUi* pings=nullptr,bool interactive=false);
void ShowAllianceExpandedMap(ImTextureRef texture, const ImVec2 &size, bool blue, bool local_trial,luojiamaster::PingUi* pings=nullptr, bool loopback=false);
void ShowCupVenueMap(const State& state, ImTextureRef texture, const ImVec2 &size, bool blue, bool team_known, CupMapReplay* local_replay = nullptr,
                     const TeammateViewState* peers = nullptr, float cards_height = 0.f, unsigned* drawn = nullptr,
                     luojiamaster::PingUi* pings=nullptr,bool interactive=false);

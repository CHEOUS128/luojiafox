#pragma once
#include "app/application_types.h"

namespace RoboGo::platform { class PlatformBackend; }
namespace RoboGo::app {
struct SessionChoice {
    Competition competition = Competition::Ul2027;
    bool local_trial = false;
};
std::optional<SessionChoice> RunCompetitionLauncher(platform::PlatformBackend &backend);

}

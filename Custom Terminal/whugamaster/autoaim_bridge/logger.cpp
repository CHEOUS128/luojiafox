#include "tools/logger.hpp"
#include <spdlog/sinks/stdout_sinks.h>

namespace tools {
std::shared_ptr<spdlog::logger> logger() {
  static auto log = [] {
    auto result = spdlog::stderr_logger_mt("whuga-game-observation");
    result->set_level(spdlog::level::warn);
    return result;
  }();
  return log;
}
}

#include "tools/logger.hpp"
#include <spdlog/sinks/null_sink.h>
namespace tools {
std::shared_ptr<spdlog::logger> logger()
{
  static auto log = std::make_shared<spdlog::logger>(
    "target-timing-test", std::make_shared<spdlog::sinks::null_sink_mt>());
  return log;
}
}

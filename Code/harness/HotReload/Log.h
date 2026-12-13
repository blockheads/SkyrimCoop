#pragma once
#include <memory>
#include <spdlog/logger.h>

namespace CoopReload
{
#if COOP_TEST_HARNESS
// Retired workers keep a valid logger while the new client takes over the log files.
[[nodiscard]] std::shared_ptr<spdlog::logger> MakeLogger(spdlog::sinks_init_list aSinks);
#else
[[nodiscard]] inline std::shared_ptr<spdlog::logger> MakeLogger(spdlog::sinks_init_list aSinks)
{
    return std::make_shared<spdlog::logger>("", aSinks);
}
#endif
} // namespace CoopReload

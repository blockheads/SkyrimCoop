#pragma once
#include <join/ProgressTypes.h>
#include <optional>

namespace Coop::Native
{
// Register once when the UI is ready. Stop on the same thread before unloading.
[[nodiscard]] bool WatchProgress();
void StopWatchingProgress();

// Between frames, after installation. Keep the previous baseline if Skyrim is busy.
[[nodiscard]] std::optional<ProgressFacts> ReadProgress();
} // namespace Coop::Native

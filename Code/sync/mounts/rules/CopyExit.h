#pragma once
#include <cstdint>
#include <mounts/CopyExitTypes.h>
#include <optional>

namespace Coop
{
enum class SitWrite : uint8_t
{
    Write,   // replay's sit, as before
    Release, // replay's sit, and the copy no longer waits for its exit
    Defer    // keep the shown sit; the main thread finishes the exit
};

[[nodiscard]] SitWrite DecideSitWrite(std::optional<uint32_t> aAwaitedCell, uint8_t aShown, uint8_t aReplayed,
                                      bool aNear, uint32_t aCell);
[[nodiscard]] bool FinishesExit(const CopyExit& aExit, const ExitReading& aNow);
} // namespace Coop

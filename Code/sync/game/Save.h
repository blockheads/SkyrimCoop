#pragma once
#include <join/SavePublication.h>

namespace Coop
{
struct GameInput;
struct SaveBlock
{
    SaveFailure reason{};
    PlayerId chooser{};
};

// Only a fresh request can ask to end existing gift windows. A writer always observes.
[[nodiscard]] SaveBlock CheckHostSave(const SavePublication& aPublication, const SavePublication::View& aPinned,
                                      const GameInput* apInput, std::optional<SaveRequest> aRequest = {});
} // namespace Coop

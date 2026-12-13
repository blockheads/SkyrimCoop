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

// Read only the published boundary and the live inbox. Safe during the VM freeze.
[[nodiscard]] SaveBlock CheckHostSave(const SavePublication& aPublication, const SavePublication::View& aPinned,
                                      const GameInput* apInput);
} // namespace Coop

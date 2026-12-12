#pragma once
#include <join/SaveTypes.h>

namespace Coop
{
// Facts about one 442580 invocation. The engine may return true on paths which never prepare a world.
struct LoadProof
{
    bool started{};
    bool prepared{};
    bool world{};
    std::optional<bool> finished;
    std::optional<bool> recordsMatch;
};

[[nodiscard]] LoadResult CheckTransfer(const LoadProof& aProof, bool aReady, bool aExpired);
} // namespace Coop

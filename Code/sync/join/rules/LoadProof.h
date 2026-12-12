#pragma once
#include <join/SaveTypes.h>
#include <string_view>

namespace Coop
{
// Facts about one 442580 invocation. The engine may return true on paths which never prepare a world.
struct LoadProof
{
    bool nameMatches{};
    bool prepared{};
    bool world{};
    std::optional<bool> finished;
    std::optional<bool> recordsMatch;
};

[[nodiscard]] bool MatchesTransfer(std::string_view aFile, std::string_view aExpected);
// An ordinary host save can predate this mod. A missing co-save is allowed, a damaged one is not.
[[nodiscard]] LoadResult CheckHostLoad(const LoadProof& aProof, bool aReady, bool aExpired);
[[nodiscard]] LoadResult CheckTransfer(const LoadProof& aProof, bool aReady, bool aExpired);
} // namespace Coop

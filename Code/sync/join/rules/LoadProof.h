#pragma once
#include <join/SaveTypes.h>
#include <join/rules/CoSaveFiles.h>
#include <string_view>

namespace Coop
{
struct LoadEvent
{
    enum Kind : uint8_t
    {
        Started,
        Preparing,
        Finished,
        World,
        Records,
        Revert
    } kind;
    std::string file;
    bool success{};
    WorldRecord record;
};

// Facts about one 442580 invocation. The engine may return true on paths which never prepare a world.
struct LoadProof
{
    bool nameMatches{};
    bool prepared{};
    bool world{};
    std::optional<bool> finished;
    std::optional<bool> recordsMatch;
    bool entered{};
};

[[nodiscard]] bool MatchesTransfer(std::string_view aFile, std::string_view aExpected);
// An empty stem denotes an ordinary save. Its records are checked when the archive opens them.
[[nodiscard]] LoadProof ObserveLoad(LoadProof aProof, const LoadEvent& aEvent, std::string_view aStem,
                                    std::string_view aExpected);

// An ordinary host save can predate this mod. A missing co-save is allowed, a damaged one is not.
// Report the main menu only after the engine and loading menu have settled.
[[nodiscard]] LoadResult CheckHostLoad(const LoadProof& aProof, bool aReady, bool aExpired, bool aMainMenu = false);
[[nodiscard]] LoadResult CheckTransfer(const LoadProof& aProof, bool aReady, bool aExpired, bool aMainMenu = false);
} // namespace Coop

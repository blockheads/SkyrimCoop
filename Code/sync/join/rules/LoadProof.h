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

enum class BackupSource : uint8_t { Refuse, Archive, Solo };
[[nodiscard]] BackupSource PlanBackup(bool aBackup, bool aLoad, bool aDisplaced, LoadStatus aRecords);
[[nodiscard]] std::shared_ptr<const std::string> BackupProof(const std::shared_ptr<const std::string>& aOriginal);
[[nodiscard]] bool ConfirmBackup(const NativeSave* apFiles, std::string_view aExpected);
enum class ReturnAction : uint8_t { Submit, Wait, Expire, Finish };
[[nodiscard]] ReturnAction PlanReturn(LoadResult aResult, bool aIdle, uint64_t aSince, uint64_t aNow);
[[nodiscard]] bool AwaitingLoad(LoadResult aResult);
[[nodiscard]] LoadResult CompleteReturn(LoadResult aResult, bool aIdentity);
[[nodiscard]] bool CanSubmitLoad(bool aLoading, SaveKey aKey, bool aBackup, bool aRecords);
[[nodiscard]] bool RecoverArchive(LoadResult aResult, uint32_t aVersion);
[[nodiscard]] bool DetachTransfer(std::optional<std::string_view> aStem);
struct LoadEffects
{
    bool start{}, forget{}, clear{}, restartTimer{}, displace{}, archive{};
};
[[nodiscard]] LoadEffects OnLoadEvent(LoadEvent::Kind aKind, bool aTransfer, SaveKey aKey, const LoadProof* apProof);
struct LoadReport
{
    bool backup{}, detach{}, publish{}, project{};
};
[[nodiscard]] LoadReport ReportLoad(SaveKey aKey, LoadResult aPrevious, LoadResult aCurrent,
                                    bool aAttached, bool aDetached);
[[nodiscard]] bool AdoptGuest(SaveKey aKey, const WorldSave* apProjection);
} // namespace Coop

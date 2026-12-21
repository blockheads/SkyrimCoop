#pragma once
#include <copy/CopyTypes.h>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace Coop
{
enum class AppearanceUpdate : uint8_t
{
    Parts,
    SwitchRace,
    SwitchRaceAndRebuild
};

[[nodiscard]] AppearanceUpdate DecideAppearance(bool aRaceChanged, bool aHasModel);
[[nodiscard]] CopyLifeAction MaintainCopyLife(CopyVitality aSeen);
[[nodiscard]] FurnitureWork DecideFurniture(bool aSeated, const FurnitureReading& aSeen);
[[nodiscard]] bool SameCondition(ActorCondition aSeen, const ActorCondition& aTarget);
[[nodiscard]] std::vector<PoolWrite> ReconcilePools(const ActorCondition& aSeen, const ActorCondition& aTarget);
[[nodiscard]] bool AcceptFactions(PlayerId aSender, const ActorRole* apRole, const ActorFactions& aChange);
[[nodiscard]] std::vector<FactionRank> ReconcileFactions(std::span<const FactionRank> aSeen,
                                                          std::span<const FactionRank> aTarget);
[[nodiscard]] bool NeedsDraw(const NativeActor& aSeen, const ActorCondition& aTarget);
[[nodiscard]] std::optional<bool> CorrectDraw(const NativeActor& aSeen, const ActorCondition& aTarget,
                                              const uint64_t* apDue, uint64_t aNow);
[[nodiscard]] bool CanRender(BuildStep aStep);
[[nodiscard]] bool DressedForDisplay(BuildStep aNext, const ActorCondition& aSeen, const ActorCondition& aTarget);
[[nodiscard]] std::optional<uint64_t> PlayedThrough(const ActorKey& aKey, std::span<const GraphTime> aPlayed);
[[nodiscard]] const GraphTime* PlayedBy(const ActorKey& aKey, std::span<const GraphTime> aPlayed);
// The tick a copy must have played to be shown. One that keeps up needs no more than was due at its first job.
[[nodiscard]] uint64_t ShowFrom(uint64_t aReceived, uint64_t aDue, bool aLevel);
[[nodiscard]] std::string_view WaitingFor(bool aBuilt, bool aLanded, bool aPosed, bool aDressed);
// A new model gets its own second.
void RestartFirstFrame(FirstFrameClock& aClock, uint64_t aNow);
// No copy can get ready while no frame runs, so one long frame counts for 100 ms at most.
[[nodiscard]] FirstFrameClock RunFirstFrame(FirstFrameClock aClock, uint64_t aNow);
[[nodiscard]] bool HoldFirstFrame(std::string_view aReason, uint64_t aRunning);
[[nodiscard]] FirstFrameClock StartFirstFrame(FirstFrameClock aClock, uint64_t aNow, bool aPlayer, bool aLanded,
                                              bool aOwnerElsewhere);
[[nodiscard]] bool ReadyToShow(const ActorKey& aKey, bool aPositioned, std::optional<uint64_t> aPoint,
                               std::optional<uint64_t> aThrough);
[[nodiscard]] bool CanRefreshNpc(const ActorRecord* apRecord, ActorLife aBody);
[[nodiscard]] bool NeedsPackageRefresh(const Representation& aRow, const NativeActor& aSeen);
[[nodiscard]] bool StartingNpc(const Representation& aRow);
[[nodiscard]] bool CanRegister(const ActorRole* apCurrent, ActorLife aBody, bool aRetired);
[[nodiscard]] LifeStep DecideLife(const ActorRole* apRole, PlayerId aPlayer, ActorLife aBody, bool aAlive,
                                  bool aRetired);
[[nodiscard]] std::optional<ActorRecord> DecideActorReport(PlayerId aHost, PlayerId aSender, const ActorRole* apRole,
                                                           const ActorReport& aReport, bool aRetired);
[[nodiscard]] bool CanRetire(PlayerId aHost, PlayerId aSender, const ActorRole* apRole, ActorLife aBody);
[[nodiscard]] bool ValidLook(ActorLife aBody, const Gaze& aLook);
// The native registry owns a copy from creation, before the serial view has its first binding.
[[nodiscard]] bool AllowEngineActivity(bool aCopy, Activity aActivity, bool aReadyToRender = false);
[[nodiscard]] bool AllowActivity(const CopyView* apView, const ActorKey& aKey, bool aNpc, Activity aActivity);
[[nodiscard]] bool EquipmentInstalled(BuildStep aAttempted, BuildStep aNext);
[[nodiscard]] bool PresentHere(PlayerId aHere, const ActorRecord& aRecord);
[[nodiscard]] bool CanKeepShowing(const Representation& aCurrent, const ActorRecord& aNext);
[[nodiscard]] bool CurrentCallback(const Representation* apRow, const ActorKey& aKey);
[[nodiscard]] bool AcceptChange(WorldId aWorld, const Representation* apRow, const RegistrationChange& aChange);
[[nodiscard]] bool RemovalBlocked(const ActorLife& aBody, const std::optional<NativeActor>& aSeen);
[[nodiscard]] bool MatchesLife(const Representation* apRow, ActorLife aBody);
struct BuildRetry
{
    BuildStep step{};
    uint64_t due{};
    std::size_t attempt{};
};
[[nodiscard]] std::optional<BuildRetry> RetryBuild(BuildStep aAttempted, BuildStep aNext, const ActorRecord& aRecord,
                                                   const std::optional<NativeActor>& aSeen,
                                                   const BuildRetry* apPrevious, uint64_t aNow);

enum class BuildWork : uint8_t
{
    Sleep,
    Observe,
    Apply
};
[[nodiscard]] BuildWork AfterBuild(BuildStep aAttempted, BuildStep aNext, const std::optional<ActorKey>& aBefore,
                                   const std::optional<ActorKey>& aAfter);
[[nodiscard]] NpcChoice ChooseNpc(const NativeActor& aSeen, const Appearance& aTarget);
[[nodiscard]] BuildStep DecideBuild(WorldId aWorld, ActorLife aBody, const ActorReport* apTarget,
                                    const std::optional<ActorKey>& aBinding, const std::optional<NativeActor>& aSeen,
                                    bool aStartingNpc = false, CopyKind aKind = CopyKind::Player);

// Player copies exist only to show worn and held gear. Non-player copies own lootable inventories.
[[nodiscard]] std::vector<CopyDrop> ExcessCopyItems(CopyKind aKind, const std::map<ItemId, int32_t>& aCarried,
                                                    std::span<const Garment> aWorn, const Hands& aHands,
                                                    std::span<const Garment> aTargetWorn = {},
                                                    const Hands& aTargetHands = {});
} // namespace Coop

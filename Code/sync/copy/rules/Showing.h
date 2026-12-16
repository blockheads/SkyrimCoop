#pragma once
#include <Values/GraphPlayback.h>
#include <copy/rules/Representation.h>
#include <set>

// When this game may change, reveal or retire the copy of another game's actor.
namespace Coop
{
struct CopyValues
{
    std::optional<ActorKey> installed;
    Attributes all;
    AttributeMask pending;
};
struct ValueWork
{
    AttributeMask pending;
    bool write{};
};
[[nodiscard]] ValueWork DecideValueWork(const Representation* apRow, const CopyValues& aValues,
                                        std::span<const ActorLife> aPaired);
[[nodiscard]] bool InvalidatesTraining(bool aPlayer, const AttributeMask& aWritten);

struct FactionWork
{
    bool forget{};
    bool write{};
};
[[nodiscard]] FactionWork DecideFactionWork(const Representation* apRow, const std::optional<ActorKey>& aInstalled,
                                            const std::set<uint32_t>& aChanged, std::span<const ActorLife> aPaired);

// The graph update a new model must reach before it is shown.
struct PoseCutoff
{
    GraphStreamId stream;
    uint64_t tick{};
    bool installed{};
};
[[nodiscard]] PoseCutoff FollowRun(PoseCutoff aHeld, const GraphRun& aRun);
struct PoseCheck
{
    std::optional<uint64_t> point;
    std::optional<uint64_t> through;
};
[[nodiscard]] PoseCheck CheckPose(const ActorKey& aKey, bool aDead, const PoseCutoff* apCutoff,
                                  std::span<const GraphTime> aPlayed);
[[nodiscard]] bool SkipsPlacement(const ActorRecord& aRecord);

struct SeatTarget
{
    bool seated{};
    BipedState biped;
};
[[nodiscard]] SeatTarget ReportedSeat(const ActorCondition& aState);
[[nodiscard]] bool ReleasesSeat(FurnitureWork aWork, bool aReportedDead, bool aSeenDead);

enum class PackageStep : uint8_t
{
    Keep,
    Rearm,
    Refresh
};
[[nodiscard]] PackageStep DecidePackage(BuildStep aAttempted, const Representation& aRow,
                                        const std::optional<NativeActor>& aSeen, bool aAccepting);

[[nodiscard]] bool DelaysRetirement(ActorLife aBody, std::span<const ActorLife> aRetained,
                                    std::span<const ActorLife> aPaired, std::span<const ActorLife> aCasters);
enum class PendingWork : uint8_t
{
    Wait,
    Observe,
    Build
};
[[nodiscard]] PendingWork DecidePending(ActorLife aBody, bool aChecking, std::span<const ActorLife> aPaired);

enum class ChangeStep : uint8_t
{
    Ignore,
    RetireAgain,
    Rebind
};
[[nodiscard]] ChangeStep DecideChange(const CopyView& aView, const Representation* apRow, const ActorKey* apBlocked,
                                      const RegistrationChange& aChange);

[[nodiscard]] bool ClearsRanks(BuildStep aStep);
// Empty for a player's copy, which takes the whole appearance instead of a template.
[[nodiscard]] std::optional<NpcChoice> ChooseTemplate(const NativeActor& aSeen, const Appearance& aTarget);
} // namespace Coop

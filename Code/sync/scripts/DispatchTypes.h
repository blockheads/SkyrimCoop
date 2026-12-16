#pragma once
#include <scripts/WaitTypes.h>
#include <set>

namespace Coop
{
struct CopyView;
enum class StageDelivery : uint8_t;

struct ScriptOrigin
{
    ScriptStack stack;
    bool owned{};
};

struct BodyRecipients
{
    bool local{};
    std::vector<ActorLife> send;
    std::vector<BodyDrop> drops;
};

struct BodyDestination
{
    PlayerId player{};
    std::optional<BodyDrop> drop;
};

enum class StageEntry : uint8_t
{
    Ignore,
    Queue,
    Full
};

// The installed quest records are fixed for one world, independent of VM stack lifetimes.
enum class StageProbe : uint8_t
{
    Ignore,
    Reference,
    Stage
};

struct ScriptRecords
{
    const std::set<uint32_t>& learned;
    [[nodiscard]] bool Personal(uint64_t aHandle) const;
    [[nodiscard]] bool GuestMethod(const ScriptView& aView, uint32_t aQuest) const;
    [[nodiscard]] StageProbe HostStage(const ScriptView& aView, const StageRequest& aStage,
                                       std::optional<bool> aReferences = {}) const;
    [[nodiscard]] std::optional<ScriptCause> Event(const ScriptView& aView, ScriptEvent aEvent,
                                                   std::optional<ScriptCause> aParent,
                                                   std::optional<ScriptCause> aTimer) const;
    [[nodiscard]] ScriptCause Query(const ScriptView& aView, std::optional<ScriptCause> aParent, uint64_t aSelf,
                                    std::span<const uint32_t> aArguments, std::string_view aName) const;
    [[nodiscard]] ScriptOrigin Native(const ScriptView& aView, const ScriptStack* apStack, uint64_t aCaller,
                                      uint32_t aQuest) const;
    [[nodiscard]] BodyRecipients Invoke(const ScriptView& aView, const ScriptCause& aCause, const BodyMethod& aMethod,
                                        std::optional<BodyDrop> aProblem) const;
    [[nodiscard]] std::optional<BodyDrop> Receive(const CopyView& aView, const BodyCall& aCall, bool aActive) const;
    [[nodiscard]] bool Present(ActorLife aLocal, const BodyCall& aCall, bool aActive) const;
    [[nodiscard]] std::optional<ScriptAction> RequestStage(const ScriptView& aView, const ScriptCause& aCause,
                                                           uint32_t aOrigin, uint32_t aQuest, uint32_t aStage) const;
    [[nodiscard]] StageEntry AdmitStage(bool aPort, const ScriptAction& aRequest,
                                        std::span<const PendingStage> aStages) const;
    [[nodiscard]] StageDelivery DeliverStage(const ScriptView& aView, const ScriptAction& aOrder,
                                             bool aInTransit) const;
};

struct StageFacts
{
    uint16_t current{};
    bool stopped{}, done{}, repeats{};
    [[nodiscard]] bool Accept(uint16_t aStage) const;
};

enum class HelperRoute : uint8_t
{
    Here,
    Drop,
    Relay
};

enum class DelayedCast : uint8_t
{
    Ignore,
    Original,
    Target
};

struct ScriptReplay
{
    [[nodiscard]] static std::optional<ScriptCause> Parent(WorldId aWorld, const ScriptCause* apActive, bool aSameCalls,
                                                           const ScriptCause* apStory,
                                                           std::optional<ScriptCause> aLine);
    [[nodiscard]] static std::optional<ScriptCause> Stat(const ScriptView& aView, const PlayerStat& aCall);
    [[nodiscard]] static bool SameQuest(uint64_t aCaller, uint32_t aQuest);
    [[nodiscard]] static HelperRoute Helper(const ScriptInvocation& aInvocation);
    [[nodiscard]] static DelayedCast Cast(const ScriptView& aView, const DelayedScript& aJob, bool aActive);
    [[nodiscard]] static bool Menu(bool aDead, bool aDisabled, bool aProcess);
    [[nodiscard]] static bool KnownReward(Award aKind, bool aQuiet, bool aKnown);
};

enum class FilterProbe : uint8_t
{
    Skip,
    Item,
    Match
};

struct ScriptWatch
{
    [[nodiscard]] static bool Inspect(uint32_t aQuest, ItemId aItem);
    [[nodiscard]] static std::optional<uint32_t> Quest(uint64_t aCaller, const ScriptCause& aCause,
                                                       const NativeCall& aCall, ItemId aItem);
    [[nodiscard]] static bool Alias(uint32_t aRequested, uint32_t aOwner, bool aTemporary, bool aStopped);
    [[nodiscard]] static FilterProbe Match(bool aEmpty, std::optional<bool> aItem = {});
    [[nodiscard]] static WatchedItem Select(WatchedItem aCurrent, uint32_t aQuest, uint32_t aSlot, bool aEmpty,
                                            bool aItem);
};

} // namespace Coop

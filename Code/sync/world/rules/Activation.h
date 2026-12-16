#pragma once
#include <core/rules/Object.h>
#include <party/ActivityTypes.h>
#include <world/ObjectTypes.h>

namespace Coop
{
enum class UseStep : uint8_t
{
    Reject,
    Refresh,
    Activate,
    OfferPlant,
    WaitForModel,
    Apply
};

struct UsePlan
{
    UseStep step{UseStep::Reject};
    ObjectReport edit;
    uint32_t capture{};
};

// 19526 can change the destroyed bit even when only health was written.
inline constexpr uint32_t kDamageCapture = ObjectHealth | ObjectFlags;

[[nodiscard]] PressStep DecidePress(const Activation& aPress, bool aHost);
[[nodiscard]] bool MayUse(PlayerId aSender, const ActorFacts& aPlayer, const ObjectUse& aUse);
[[nodiscard]] bool CanDeferRefresh(const ObjectUse& aUse, ActionId aCompleted);
[[nodiscard]] uint64_t NextRefreshRead(uint64_t aFrame, unsigned aRetry);
[[nodiscard]] bool ProbeOnCellLoad(uint32_t aObserved, uint64_t aDue);
[[nodiscard]] UsePlan DecideUse(const ObjectUse& aUse, const ObjectFacts& aObject, ActionId aUsed, bool aHostPlayer,
                                bool aPicking);
[[nodiscard]] bool CompletesPick(const ObjectOrder& aReply, const HarvestGrant& aGrant, PlayerId aWinner);
[[nodiscard]] bool CanPick(const ObjectFacts& aObject, const HarvestGrant& aGrant, ActorLife aHere);
[[nodiscard]] bool SendClip(const std::string& aName);
[[nodiscard]] bool ProposeDamage(float aBefore, float aAfter);

struct PressPlan
{
    PressStep step{};
    bool predict{}, order{};
};
enum class LocalActivation : uint8_t
{
    Native,
    Consume,
    Refuse,
    Observe
};
struct LocalResult
{
    std::optional<ObjectUse> unlock;
    std::optional<bool> lid;
};
enum class OpenStep : uint8_t
{
    Ignore,
    Record,
    Close
};
struct LidChange
{
    bool report{};
    uint32_t next{};
};

[[nodiscard]] PressPlan StartPress(const Activation& aPress, bool aHost);
[[nodiscard]] LocalActivation HandlePress(PressStep aStep, bool aHost, const Activation& aBefore);
[[nodiscard]] bool PlayerActivation(bool aDefault, bool aObject, bool aPlayer);
[[nodiscard]] LocalActivation DispatchPress(bool aPhysical, bool aControl);
[[nodiscard]] LocalResult FinishActivation(bool aHost, const Activation& aBefore, const Activation& aAfter);
[[nodiscard]] OpenStep ObserveOpen(bool aHost, bool aOpen, bool aApplying, bool aContainer);
[[nodiscard]] LidChange ChangeLid(bool aHost, uint32_t aPrevious, uint32_t aForm, bool aOpen);
[[nodiscard]] uint32_t ObserveDirty(bool aHost, uint32_t aForm, uint32_t aFields, uint32_t aLid);
[[nodiscard]] bool RecordWorldChange(bool aHost, bool aApplying);

enum class DamageRoute : uint8_t
{
    Native,
    Inspect,
    Suppress,
    Report
};
[[nodiscard]] DamageRoute RouteWorldDamage(bool aApplying, std::optional<bool> aCopy = {});
[[nodiscard]] bool PlayRemoteLever(bool aHere, const PullResult& aResult);
[[nodiscard]] bool ReportClosedLid(const std::optional<ObjectFacts>& aHere);
[[nodiscard]] ObjectVerb AfterHarvest(const ObjectFacts& aBefore, const std::optional<ObjectFacts>& aAfter);

enum class ObjectDispatch : uint8_t
{
    Ignore,
    Reply,
    Lookup,
    Read
};
enum class PullStep : uint8_t
{
    Refresh,
    Capture,
    CaptureAndPlay
};

[[nodiscard]] std::optional<uint32_t> CancelDamage(const ObjectEvent& aEvent);
[[nodiscard]] std::optional<ObjectReport> CompleteHarvest(const ObjectUse& aReply, const HarvestGrant& aGrant,
                                                           const std::optional<ObjectFacts>& aHere);
[[nodiscard]] ObjectDispatch DispatchOrder(const ObjectOrder& aOrder, PlayerId aHost, ActionId aCompleted,
                                            bool aPicking);
[[nodiscard]] std::optional<UsePlan> PlanImmediateUse(const ObjectUse& aUse, const std::optional<ObjectFacts>& aHere,
                                                      ActionId aUsed, bool aLocal, bool aPicking);
[[nodiscard]] PullStep FinishPull(const ObjectFacts& aHere, const PullResult& aPull);
[[nodiscard]] bool ReplaceDamage(const ObjectReport* apCut, const ObjectReport& aProposed);
} // namespace Coop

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
} // namespace Coop

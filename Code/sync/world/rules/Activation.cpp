#include <array>
#include <cmath>
#include <world/rules/Activation.h>

namespace Coop
{
PressStep DecidePress(const Activation& aPress, bool aHost)
{
    // 17922 would move a copy through a load door. 17887 would open a locked chest for free.
    if (!aPress.form || !aPress.base || aPress.locked || aPress.kind == ObjectKind::Passage ||
        aPress.kind == ObjectKind::Chest || aPress.kind == ObjectKind::Other || aPress.kind == ObjectKind::Cell ||
        aPress.kind == ObjectKind::Hazard)
        return PressStep::Local;
    if (aPress.moving)
        return PressStep::Refuse;
    // The host's native call runs the scripts. A guest can already play a physical action.
    return aHost || aPress.blocked || aPress.kind == ObjectKind::Plant ? PressStep::Order : PressStep::Predict;
}

bool MayUse(PlayerId aSender, const ActorFacts& aPlayer, const ObjectUse& aUse)
{
    if (aPlayer.owner != aSender || !aPlayer.player || aPlayer.body != aUse.player || !ValidObject(aUse.id))
        return false;
    return aPlayer.alive || aUse.verb == ObjectVerb::Refresh || aUse.verb == ObjectVerb::Harvested ||
           aUse.verb == ObjectVerb::Refused;
}

bool CanDeferRefresh(const ObjectUse& aUse, ActionId aCompleted)
{
    // Only placed forms keep their identity while absent. An old rest cannot repair a newer one.
    return aUse.verb == ObjectVerb::Refresh && ValidObject(aUse.id) && aUse.id.birth == ActionId{} &&
           (aUse.seen == ActionId{} || aUse.seen == aCompleted);
}

uint64_t NextRefreshRead(uint64_t aFrame, unsigned aRetry)
{
    // Registration can finish just after a load callback. Then wait for the next attachment.
    constexpr std::array delays{1u, 4u, 16u, 64u};
    return aRetry < delays.size() ? aFrame + delays[aRetry] : UINT64_MAX;
}

bool ProbeOnCellLoad(uint32_t aObserved, uint64_t aDue)
{
    // A refresh omits the parent cell. CellAccess identifies requests for the cell itself.
    return aDue == UINT64_MAX && !(aObserved & CellAccess);
}

UseStep DecideUse(const ObjectUse& aUse, const ObjectFacts& aObject, ActionId aUsed, bool aHostPlayer, bool aPicking)
{
    if (aUse.verb == ObjectVerb::Refresh)
        return UseStep::Refresh;
    const auto& here = aObject.state;
    if (here.flags.deleted || here.flags.disabled || aPicking)
        return UseStep::Reject;
    switch (aUse.verb)
    {
    case ObjectVerb::Activate:
        if (aUse.base != aObject.base || aUsed != aUse.seen || here.lock.locked || aObject.moving ||
            (aObject.kind == ObjectKind::Door && here.open != aUse.open))
            return UseStep::Reject;
        if (aObject.kind == ObjectKind::Plant)
        {
            if (here.harvested)
                return UseStep::Reject;
            return aHostPlayer || aObject.blocked ? UseStep::Activate : UseStep::OfferPlant;
        }
        if (aObject.kind == ObjectKind::Door || aObject.kind == ObjectKind::Lever ||
            aObject.kind == ObjectKind::Activator)
            return UseStep::Activate;
        return UseStep::Reject;
    case ObjectVerb::Unlock:
        if (aUse.base != aObject.base || !here.lock.locked || here.lock.level != aUse.level)
            return UseStep::Reject;
        if (aObject.kind == ObjectKind::Door)
            return aUse.open && !here.open && !aObject.moving ? UseStep::UnlockOpen : UseStep::Unlock;
        if (aObject.kind == ObjectKind::Passage || aObject.kind == ObjectKind::Chest)
            return UseStep::Unlock;
        return UseStep::Reject;
    case ObjectVerb::Lid:
        return aObject.kind == ObjectKind::Chest && !here.lock.locked && here.open != aUse.open
                   ? UseStep::Lid
                   : UseStep::Reject;
    case ObjectVerb::Damage:
        if (!ProposeDamage(here.health, aUse.health))
            return UseStep::Reject;
        return aObject.model ? UseStep::Damage : UseStep::WaitForModel;
    default:
        return UseStep::Reject;
    }
}

bool CompletesPick(const ObjectOrder& aReply, const HarvestGrant& aGrant, PlayerId aWinner)
{
    const auto& use = aReply.use;
    return aReply.player == aWinner && use.player == aGrant.player && use.id == aGrant.id &&
           use.seen == aGrant.action && (use.verb == ObjectVerb::Harvested || use.verb == ObjectVerb::Refused);
}

bool CanPick(const ObjectFacts& aObject, const HarvestGrant& aGrant, ActorLife aHere)
{
    return aHere == aGrant.player && aObject.kind == ObjectKind::Plant && aObject.base == aGrant.base &&
           !aObject.blocked && !aObject.state.flags.deleted && !aObject.state.flags.disabled && !aObject.state.harvested;
}

bool SendClip(const std::string& aName)
{
    return !aName.empty() && aName.size() <= 1024 && aName.find('\0') == std::string::npos;
}

bool ProposeDamage(float aBefore, float aAfter)
{
    return std::isfinite(aBefore) && aAfter >= 0.f && aAfter < aBefore;
}
} // namespace Coop

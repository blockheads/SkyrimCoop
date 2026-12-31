#include <array>
#include <cmath>
#include <core/rules/Text.h>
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
    if (aPress.kind == ObjectKind::Item)
        return !aHost && aPress.blocked ? PressStep::Take : PressStep::Local;
    if (aPress.moving)
        return PressStep::Refuse;
    // The host's native call runs the scripts. A guest can already play a physical action.
    return aHost || aPress.blocked || aPress.kind == ObjectKind::Plant ? PressStep::Order : PressStep::Predict;
}

bool MayUse(PlayerId aSender, const ActorFacts& aPlayer, const ObjectUse& aUse)
{
    if (!aPlayer.player || !aPlayer.OwnedBy(aSender, aUse.player) || !ValidObject(aUse.id))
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

namespace
{
UsePlan DecideActivation(const ObjectUse& aUse, const ObjectFacts& aObject, ActionId aUsed, bool aHostPlayer)
{
    const auto& here = aObject.state;
    if (aUse.base != aObject.base || aUsed != aUse.seen || here.lock.locked || aObject.moving)
        return {};
    switch (aObject.kind)
    {
    case ObjectKind::Door:
        if (here.open != aUse.open)
            return {};
        break;
    case ObjectKind::Plant:
        if (here.harvested)
            return {};
        if (!aHostPlayer && !aObject.blocked)
            return {UseStep::OfferPlant};
        break;
    case ObjectKind::Item:
        if (!aObject.blocked)
            return {};
        break;
    case ObjectKind::Lever:
    case ObjectKind::Activator:
        break;
    default:
        return {};
    }
    return {UseStep::Activate, {}, ObjectOpen | ObjectHarvest | ObjectLocked};
}
} // namespace

UsePlan DecideUse(const ObjectUse& aUse, const ObjectFacts& aObject, ActionId aUsed, bool aHostPlayer, bool aPicking)
{
    if (aUse.verb == ObjectVerb::Refresh)
        return {UseStep::Refresh};
    const auto& here = aObject.state;
    if (here.flags.deleted || here.flags.disabled || aPicking)
        return {};
    ObjectReport edit{aUse.id, aObject.base, aUsed, 0, here};
    switch (aUse.verb)
    {
    case ObjectVerb::Activate:
        return DecideActivation(aUse, aObject, aUsed, aHostPlayer);
    case ObjectVerb::Unlock: {
        if (aUse.base != aObject.base || !here.lock.locked || here.lock.level != aUse.level)
            return {};
        const bool door = aObject.kind == ObjectKind::Door;
        if (!door && aObject.kind != ObjectKind::Passage && aObject.kind != ObjectKind::Chest)
            return {};
        edit.fields = ObjectLocked;
        edit.state.lock.locked = false;
        if (door && aUse.open && !here.open && !aObject.moving)
        {
            edit.fields |= ObjectOpen;
            edit.state.open = true;
        }
        break;
    }
    case ObjectVerb::Lid:
        if (aObject.kind != ObjectKind::Chest || here.lock.locked || here.open == aUse.open)
            return {};
        edit.fields = ObjectOpen;
        edit.state.open = aUse.open;
        break;
    case ObjectVerb::Damage:
        if (!ProposeDamage(here.health, aUse.health))
            return {};
        edit.fields = ObjectHealth;
        edit.state.health = aUse.health;
        return {aObject.model ? UseStep::Apply : UseStep::WaitForModel, edit, kDamageCapture};
    default:
        return {};
    }
    return {UseStep::Apply, edit, edit.fields};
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
    return !aName.empty() && ValidText(aName, 1024);
}

bool ProposeDamage(float aBefore, float aAfter)
{
    return std::isfinite(aBefore) && aAfter >= 0.f && aAfter < aBefore;
}
} // namespace Coop

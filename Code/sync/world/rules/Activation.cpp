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
        if (aUse.base != aObject.base || aUsed != aUse.seen || here.lock.locked || aObject.moving ||
            (aObject.kind == ObjectKind::Door && here.open != aUse.open))
            return {};
        if (aObject.kind == ObjectKind::Plant)
        {
            if (here.harvested)
                return {};
            if (!aHostPlayer && !aObject.blocked)
                return {UseStep::OfferPlant};
        }
        else if (aObject.kind != ObjectKind::Door && aObject.kind != ObjectKind::Lever &&
                 aObject.kind != ObjectKind::Activator)
            return {};
        return {UseStep::Activate, {}, ObjectOpen | ObjectHarvest | ObjectLocked};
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
    return !aName.empty() && aName.size() <= 1024 && aName.find('\0') == std::string::npos;
}

bool ProposeDamage(float aBefore, float aAfter)
{
    return std::isfinite(aBefore) && aAfter >= 0.f && aAfter < aBefore;
}

PressPlan StartPress(const Activation& aPress, bool aHost)
{
    const auto step = DecidePress(aPress, aHost);
    return {step, step == PressStep::Predict && aPress.kind == ObjectKind::Lever,
            step == PressStep::Order || step == PressStep::Predict};
}

LocalActivation HandlePress(PressStep aStep, bool aHost, const Activation& aBefore)
{
    if (aStep == PressStep::Refuse)
        return LocalActivation::Refuse;
    if (aStep == PressStep::Order)
        return LocalActivation::Consume;
    return !aHost && (aBefore.locked || aBefore.kind == ObjectKind::Chest) ? LocalActivation::Observe
                                                                         : LocalActivation::Native;
}

bool PlayerActivation(bool aDefault, bool aObject, bool aPlayer)
{
    return !aDefault && !aObject && aPlayer;
}

LocalActivation DispatchPress(bool aPhysical, bool aControl)
{
    if (!aPhysical)
        return LocalActivation::Native;
    return aControl ? LocalActivation::Observe : LocalActivation::Refuse;
}

LocalResult FinishActivation(bool aHost, const Activation& aBefore, const Activation& aAfter)
{
    if (aHost || aBefore.form != aAfter.form || aBefore.base != aAfter.base)
        return {};
    LocalResult result;
    if (aBefore.locked && !aAfter.locked)
        result.unlock = ObjectUse{{}, {aBefore.form}, ObjectVerb::Unlock, {}, aBefore.base, aAfter.open, aBefore.level};
    if (aBefore.kind == ObjectKind::Chest && aBefore.open != aAfter.open)
        result.lid = aAfter.open;
    return result;
}

OpenStep ObserveOpen(bool aHost, bool aOpen, bool aApplying, bool aContainer)
{
    if (aHost)
        return OpenStep::Record;
    return !aOpen && !aApplying && aContainer ? OpenStep::Close : OpenStep::Ignore;
}

LidChange ChangeLid(bool aHost, uint32_t aPrevious, uint32_t aForm, bool aOpen)
{
    if (aHost || (aPrevious == aForm) == aOpen)
        return {};
    return {true, aOpen ? aForm : 0};
}

uint32_t ObserveDirty(bool aHost, uint32_t aForm, uint32_t aFields, uint32_t aLid)
{
    if (aHost)
        return aFields;
    return aForm == aLid ? aFields & ObjectOpen : 0u;
}

bool RecordWorldChange(bool aHost, bool aApplying)
{
    return aHost || !aApplying;
}

DamageRoute RouteWorldDamage(bool aApplying, std::optional<bool> aCopy)
{
    if (aApplying)
        return DamageRoute::Native;
    if (!aCopy)
        return DamageRoute::Inspect;
    return *aCopy ? DamageRoute::Suppress : DamageRoute::Report;
}

bool PlayRemoteLever(bool aHere, const PullResult& aResult)
{
    return !aHere && !aResult.clip.empty();
}

bool ReportClosedLid(const std::optional<ObjectFacts>& aHere)
{
    return aHere && aHere->kind == ObjectKind::Chest && !aHere->state.open;
}

ObjectVerb AfterHarvest(const ObjectFacts& aBefore, const std::optional<ObjectFacts>& aAfter)
{
    return aAfter && aAfter->address == aBefore.address && aAfter->state.harvested ? ObjectVerb::Harvested
                                                                                 : ObjectVerb::Refused;
}

std::optional<uint32_t> CancelDamage(const ObjectEvent& aEvent)
{
    const auto* change = std::get_if<ObjectDirty>(&aEvent);
    if (change && (change->fields & ObjectHealth))
        return change->form;
    return {};
}

std::optional<ObjectReport> CompleteHarvest(const ObjectUse& aReply, const HarvestGrant& aGrant,
                                             const std::optional<ObjectFacts>& aHere)
{
    if (!aHere || aReply.verb != ObjectVerb::Harvested || !CanPick(*aHere, aGrant, aReply.player))
        return {};
    // The actual player already has the produce. Never add another copy to the host's inventory.
    ObjectReport result{aGrant.id, aHere->base, aGrant.action, ObjectHarvest};
    result.state.harvested = true;
    return result;
}

ObjectDispatch DispatchOrder(const ObjectOrder& aOrder, PlayerId aHost, ActionId aCompleted, bool aPicking)
{
    const auto& use = aOrder.use;
    if (use.verb == ObjectVerb::Harvested || use.verb == ObjectVerb::Refused)
        return aPicking ? ObjectDispatch::Reply : ObjectDispatch::Ignore;
    if (aOrder.player != aHost && CanDeferRefresh(use, aCompleted))
        return ObjectDispatch::Lookup;
    return ObjectDispatch::Read;
}

std::optional<UsePlan> PlanImmediateUse(const ObjectUse& aUse, const std::optional<ObjectFacts>& aHere,
                                      ActionId aUsed, bool aLocal, bool aPicking)
{
    if (!aHere)
        return {};
    return DecideUse(aUse, *aHere, aUsed, aLocal, aPicking);
}

PullStep FinishPull(const ObjectFacts& aHere, const PullResult& aPull)
{
    // A blocked activation can return false after delivering OnActivate.
    if (!aPull.activated && !aHere.blocked && aPull.clip.empty())
        return PullStep::Refresh;
    return SendClip(aPull.clip) ? PullStep::CaptureAndPlay : PullStep::Capture;
}

bool ReplaceDamage(const ObjectReport* apCut, const ObjectReport& aProposed)
{
    return !apCut || aProposed.state.health < apCut->state.health;
}
} // namespace Coop

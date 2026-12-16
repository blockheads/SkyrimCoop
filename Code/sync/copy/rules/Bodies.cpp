#include <algorithm>
#include <cmath>
#include <copy/CopyTypes.h>

// Choices about the actor behind a copy or a report. CopyTypes.h declares them for the adapters.
namespace Coop
{
bool CopyView::LivingNpc(ActorLife aBody) const
{
    const auto row = actors.find(aBody.actor);
    if (row == actors.end())
        return false;
    const auto& record = row->second.record;
    return !record.player && record.actor.body == aBody && !record.actor.state.dead;
}

bool ShowsOnStealthMeter(CopyKind aKind)
{
    return aKind != CopyKind::Player;
}

bool CanReportPlayer(bool aInWorld, bool aCreating)
{
    // The race menu tries out faces the player has not chosen yet.
    return aInWorld && !aCreating;
}

bool CanReportLooks(const Appearance& aLooks)
{
    return aLooks.base && aLooks.base < 0xff000000 && aLooks.race;
}

bool StartsNewLife(const RevivalSeen& aSeen)
{
    return aSeen.wasDead && !aSeen.dead && !aSeen.player && aSeen.mode == ActorMode::Local;
}

NpcDeparture DepartureOf(const LeavingActor& aSeen)
{
    if (aSeen.disabled)
        return {.disabled = true};
    // A placed quest role continues to name the local reference after its copy retires.
    return aSeen.questRole ? NpcDeparture{false, aSeen.place} : NpcDeparture{};
}

LeaveStep DecideLeave(const DepartedCopy& aCopy, const NpcDeparture& aDeparture)
{
    if (aCopy.temporary || aCopy.player)
        return LeaveStep::Stay;
    if (aDeparture.disabled)
        return aCopy.disabled ? LeaveStep::Stay : LeaveStep::Disable;
    // Ownership remains entirely with the plugin, Skyrim or the guest journal.
    return aDeparture.place && aCopy.persistent && !aCopy.loading ? LeaveStep::Move : LeaveStep::Stay;
}

bool AwayFrom(bool aSameCell, const Location& aHere, const Location& aPlace)
{
    const bool near = std::hypot(aHere.x - aPlace.x, aHere.y - aPlace.y, aHere.z - aPlace.z) < 64.f;
    return !aSameCell || !near;
}

RetirePlan DecideRetirement(CopyKind aKind, CopyCleanup aCleanup)
{
    // A placed reference belongs to the save. A body from before a load is not ours to change,
    // and an interrupted load must settle before its spawn can be looked up again.
    const bool remove = aKind != CopyKind::Placed;
    return {.release = aCleanup == CopyCleanup::Leave,
            .remove = remove,
            .defer = remove && aCleanup == CopyCleanup::AfterLoad};
}

std::optional<Posture> RestorePosture(uint8_t aLife, const ActorCondition& aState)
{
    constexpr uint8_t kAlive = 0, kDying = 1, kDead = 2, kEssentialDown = 7, kBleedout = 8;
    const auto standsOrKneels = [](uint8_t aValue) {
        return aValue == kAlive || aValue == kEssentialDown || aValue == kBleedout;
    };
    if (aLife == kDying || aLife == kDead)
        return {};
    Posture result{aState.sneaking, {}};
    if (!aState.dead && standsOrKneels(aState.down) && standsOrKneels(aLife))
        result.life = aState.down;
    return result;
}

ValueUse DecideValueUse(const ValueSeen& aSeen, const AttributeMask& aShared)
{
    if (aSeen.value >= aShared.size())
        return ValueUse::Ignore;
    // The record carries health, magicka and stamina. Its next build step puts them right.
    if (aSeen.value >= static_cast<uint32_t>(Vital::Health) && aSeen.value <= static_cast<uint32_t>(Vital::Stamina))
        return aSeen.copy ? ValueUse::Rebuild : ValueUse::Ignore;
    if (aSeen.writing || !aShared.test(aSeen.value) || aSeen.mode == ActorMode::Hidden)
        return ValueUse::Ignore;
    return aSeen.copy ? ValueUse::Reconcile : ValueUse::Report;
}

OutfitChange DecideOutfit(std::span<const Garment> aWorn, std::span<const Garment> aWanted)
{
    const auto missing = [](std::span<const Garment> aItems, const Garment& aItem) {
        return std::ranges::find(aItems, aItem) == aItems.end();
    };
    OutfitChange change;
    for (const auto& item : aWorn)
        if (missing(aWanted, item))
            change.off.push_back(item.item);
    for (const auto& item : aWanted)
        if (item.worn && missing(aWorn, item))
            change.on.push_back(item.item);
    return change;
}

GripStart PrepareHands(bool aItemMenu, const Hands& aWanted)
{
    if (aItemMenu)
        return GripStart::Wait;
    return aWanted.both ? GripStart::SelectVoiceThenRead : GripStart::SelectVoice;
}

GripStep DecideGrip(const HandsSeen& aSeen, const Hands& aWanted)
{
    if (!aWanted.both)
        return GripStep::Each;
    const bool held = aSeen.held.both && aSeen.held.right == aWanted.right;
    return aSeen.twoHander && !held && aWanted.left == aWanted.right ? GripStep::Both : GripStep::Keep;
}

std::array<Hand, 2> HandOrder(bool aTwoHander)
{
    // A torch in the left hand must be the last write if the bow briefly fills both.
    return aTwoHander ? std::array{Hand::Right, Hand::Left} : std::array{Hand::Left, Hand::Right};
}

std::optional<HandWrite> DecideHandWrite(Hand aHand, const Hands& aHeld, const Hands& aWanted)
{
    const bool right = aHand == Hand::Right;
    const HandWrite write{.oldItem = right ? aHeld.right : aHeld.left,
                          .newItem = right ? aWanted.right : aWanted.left,
                          .oldSpell = right ? aHeld.rightSpell : aHeld.leftSpell,
                          .newSpell = right ? aWanted.rightSpell : aWanted.leftSpell,
                          .count = aWanted.left == aWanted.right ? 2 : 1};
    if (write.oldItem == write.newItem && write.oldSpell == write.newSpell)
        return {};
    return write;
}
} // namespace Coop

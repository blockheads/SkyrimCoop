#include <algorithm>
#include <copy/rules/Attributes.h>
#include <copy/rules/Population.h>
#include <copy/rules/Showing.h>

namespace Coop
{
namespace
{
bool Contains(std::span<const ActorLife> aBodies, ActorLife aBody)
{
    return std::ranges::find(aBodies, aBody) != aBodies.end();
}
} // namespace

ValueWork DecideValueWork(const Representation* apRow, const CopyValues& aValues, std::span<const ActorLife> aPaired)
{
    ValueWork work{aValues.pending};
    if (!apRow || !apRow->binding || !apRow->ready)
        return work;
    // A new body starts with its own values. A pair keeps the ones it began with until it ends.
    if (aValues.installed != apRow->binding)
        work.pending.set();
    work.write = work.pending.any() && !Contains(aPaired, apRow->binding->body);
    return work;
}

bool InvalidatesTraining(bool aPlayer, const AttributeMask& aWritten)
{
    // A player's skills are shared with their perks. A native write to one needs both put back.
    return aPlayer && (aWritten & SharedValues(false) & ~SharedValues(true)).any();
}

FactionWork DecideFactionWork(const Representation* apRow, const std::optional<ActorKey>& aInstalled,
                              const std::set<uint32_t>& aChanged, std::span<const ActorLife> aPaired)
{
    if (!apRow || !apRow->binding)
        return {};
    const auto& key = *apRow->binding;
    const bool forget = aChanged.contains(key.form);
    const bool installed = !forget && aInstalled == key;
    return {forget, !installed && apRow->ready && !Contains(aPaired, key.body)};
}

PoseCutoff FollowRun(PoseCutoff aHeld, const GraphRun& aRun)
{
    // On a late join the live stream may arrive while the host is requesting a fresh point.
    if (aHeld.stream != aRun.first.stream)
        aHeld = {aRun.first.stream};
    if (aHeld.installed)
        return aHeld;
    const auto last =
        std::ranges::find(aRun.inputs.rbegin(), aRun.inputs.rend(), GraphOperation::Update, &GraphInput::kind);
    if (last != aRun.inputs.rend())
        aHeld.tick = last->tick;
    return aHeld;
}

PoseCheck CheckPose(const ActorKey& aKey, bool aDead, const PoseCutoff* apCutoff, std::span<const GraphTime> aPlayed)
{
    // A corpse already present in the loaded save can have no walking stream at all.
    if (aDead || !apCutoff || apCutoff->stream.body != aKey.body)
        return {};
    return {apCutoff->tick, PlayedThrough(aKey, aPlayed)};
}

bool SkipsPlacement(const ActorRecord& aRecord)
{
    return aRecord.actor.state.dead && KindOf(aRecord) == CopyKind::Placed;
}

SeatTarget ReportedSeat(const ActorCondition& aState)
{
    if (aState.dead)
        return {};
    return {aState.seated, aState.biped};
}

bool ReleasesSeat(FurnitureWork aWork, bool aReportedDead, bool aSeenDead)
{
    // A living worker can still get up after a knockdown.
    return aWork == FurnitureWork::Stand || (aWork == FurnitureWork::Fall && aReportedDead && aSeenDead);
}

PackageStep DecidePackage(BuildStep aAttempted, const Representation& aRow, const std::optional<NativeActor>& aSeen,
                          bool aAccepting)
{
    if (!aSeen)
        return PackageStep::Keep;
    if (aSeen->state.package == aRow.record.actor.state.package)
        return PackageStep::Rearm;
    // Try the local record first. A refused package readback gets one new ordered reply,
    // even when the owner's observations have not changed since its original report.
    return aAttempted == BuildStep::State && aAccepting && NeedsPackageRefresh(aRow, *aSeen) ? PackageStep::Refresh
                                                                                             : PackageStep::Keep;
}

bool DelaysRetirement(ActorLife aBody, std::span<const ActorLife> aRetained, std::span<const ActorLife> aPaired,
                      std::span<const ActorLife> aCasters)
{
    return Contains(aRetained, aBody) || Contains(aPaired, aBody) || Contains(aCasters, aBody);
}

PendingWork DecidePending(ActorLife aBody, bool aChecking, std::span<const ActorLife> aPaired)
{
    if (Contains(aPaired, aBody))
        return PendingWork::Wait;
    return aChecking ? PendingWork::Observe : PendingWork::Build;
}

ChangeStep DecideChange(const CopyView& aView, const Representation* apRow, const ActorKey* apBlocked,
                        const RegistrationChange& aChange)
{
    // The registration that refused to go has moved on, so its removal can be tried again.
    if (apBlocked && *apBlocked == aChange.previous)
        return ChangeStep::RetireAgain;
    return AcceptChange(aView.world, apRow, aChange) && PresentHere(aView.here, apRow->record) ? ChangeStep::Rebind
                                                                                               : ChangeStep::Ignore;
}

bool ClearsRanks(BuildStep aStep)
{
    // Replacing the base can clear ranks without changing the registration or model.
    return aStep == BuildStep::Appearance;
}

std::optional<NpcChoice> ChooseTemplate(const NativeActor& aSeen, const Appearance& aTarget)
{
    return aSeen.npcBase ? std::optional{ChooseNpc(aSeen, aTarget)} : std::nullopt;
}
} // namespace Coop

#include <physics/rules/HostFlight.h>
#include <physics/rules/Observe.h>
#include <physics/rules/Playback.h>
#include <utility>

namespace Coop
{
bool IsAvailable(BodyId aId, const ActorRole* apActor, const LooseItem* apItem, const BodyTrack* apTrack)
{
    if (aId.life != LifeId{})
        return apActor && apActor->body.life == aId.life;
    if (!PlacedBody(aId.subject))
        return false;
    // A hold or a newer drop takes the object from its old stream.
    return !apItem || (apItem->present && !apItem->grip && (!apTrack || apTrack->latest.action > apItem->pose.action));
}

bool MovesSource(PlayerId aSender, const BodyEdit& aEdit, const LooseItem* apItem, const BodyTrack* apSource,
                 bool aAvailable)
{
    if (aEdit.source.life == LifeId{} && apItem && apItem->present && apItem->grip == Grip{aSender, aEdit.sourceAction})
        return true;
    return apSource && !apSource->resting && apSource->latest.action == aEdit.sourceAction &&
           apSource->writer == aSender && aAvailable;
}

bool BonesOwnActor(bool aTracked, bool aPlaced, bool aReturning)
{
    // Once bones own a life, an older root-only packet cannot move it.
    return aTracked || aPlaced || aReturning;
}

bool KeepsPlacement(const BodyTrack& aTrack)
{
    return aTrack.resting && !EndsBody(aTrack);
}

bool EndsBody(const BodyTrack& aTrack)
{
    return aTrack.latest.phase == BodyPhase::Standing;
}

ActionId RestBarrier(BodyId aId, ActionId aRest, ActionId aTrimmed)
{
    return aId.life == LifeId{} && aRest == ActionId{} ? aTrimmed : aRest;
}

const BodyTrack* CurrentFlight(const BodyTrack* apTrack, const LooseItem* apItem)
{
    return apTrack && apItem && apItem->pose.action > apTrack->latest.action ? nullptr : apTrack;
}

bool UsesKnownParts(const BodyTrack* apTrack, BodyChange aChange)
{
    // A new claim needs today's dynamic model even if a stream exists.
    // A writer can still close its flight while the host's cell is unloaded.
    return apTrack && aChange == BodyChange::Rest;
}

size_t LiveParts(const std::optional<BodyRead>& aSeen, SubjectId aCell)
{
    return aSeen && aSeen->sample.root.cell == aCell ? aSeen->sample.parts.size() : 0;
}

PlayerId BodyOwner(const ActorRole& aActor, PlayerId aFallWriter)
{
    return aActor.alive ? aActor.owner : aFallWriter;
}

EditAnswer AnswerEdit(ActorLife aHand, const BodyFacts& aFacts, const BodyTrack* apTrack, bool aAvailable,
                      const BodyEdit& aEdit)
{
    if (aHand != ActorLife{} && aHand == aEdit.player)
        if (auto next = DecideBody(aFacts, apTrack, aEdit))
            return {std::move(next)};
    return {{}, apTrack && aAvailable};
}

RestQuery DecideRestQuery(BodyId aId, bool aAvailable, const BodyTrack* apTrack)
{
    // A guest's local blast can move something the host never disturbed.
    if (aId.life != LifeId{} || !aAvailable)
        return RestQuery::Refuse;
    return apTrack ? RestQuery::Echo : RestQuery::Inspect;
}

std::optional<BodyTrack> GrantRest(const std::optional<BodyRead>& aSeen, PlayerId aHost, uint64_t aNow)
{
    if (!aSeen || !ValidBody(aSeen->sample))
        return {};
    auto sample = aSeen->sample;
    sample.tick = aNow;
    if (InMotion(sample))
        return BodyTrack{std::move(sample), aHost};
    return SetDown(std::move(sample), aHost);
}

BodyRelay DecideRelay(BodyPhase aPhase, PlayerId aWriter, PlayerId aHost, bool aGuests)
{
    if (aPhase != BodyPhase::Loose)
        return BodyRelay::Direct;
    return aWriter == aHost && !aGuests ? BodyRelay::Nobody : BodyRelay::Budgeted;
}

bool BudgetsFor(PlayerId aViewer, PlayerId aWriter, PlayerId aHost)
{
    // The host takes every sample at once. The writer already has its own.
    return aViewer != aHost && aViewer != aWriter;
}

BodyTrack CloseFlight(BodySample aSample, PlayerId aWriter, PlayerId aHost)
{
    // A living actor still owns its own get-up.
    if (aSample.phase == BodyPhase::Down)
        return SetDown(std::move(aSample), aWriter);
    if (aSample.phase == BodyPhase::Rising)
    {
        aSample.parts.clear();
        aSample.phase = BodyPhase::Standing;
    }
    return SetDown(std::move(aSample), aHost);
}

RestFate DecideRestFate(const BodyTrack* apCurrent, const BodyTrack& aAsked, const BodyRead* apSeen)
{
    const auto& sample = aAsked.latest;
    if (!apCurrent || !apCurrent->resting || apCurrent->latest.action != sample.action)
        return RestFate::Keep;
    // The native save supplies a confirmed loose placement. Keep a corpse's bones
    // while loaded, then let its next appearance start from the real ragdoll.
    if (sample.phase == BodyPhase::Loose)
        return apSeen && (apSeen->held || !SamePose(apSeen->sample, sample)) ? RestFate::Keep : RestFate::Trim;
    return sample.phase == BodyPhase::Dead && !apSeen ? RestFate::Drop : RestFate::Keep;
}

std::optional<uint64_t> NextBodySweep(uint64_t aNow, uint64_t aDue)
{
    // Settled bodies and missing models only need checking once a second.
    if (aNow < aDue)
        return {};
    return aNow + 1000;
}

FlightStep DecideFlight(const BodyTrack* apTrack, const FlightFacts& aFacts)
{
    if (!apTrack || !aFacts.available)
        return FlightStep::Discard;
    const bool lostHand = apTrack->dragger != ActorLife{} && (!aFacts.eligible || aFacts.hand != apTrack->dragger);
    const bool silent = aFacts.now > aFacts.heard && aFacts.now - aFacts.heard > 2000;
    return lostHand || silent ? FlightStep::Close : FlightStep::Keep;
}

bool SweepsTrack(const BodyTrack& aTrack, bool aAvailable)
{
    return aTrack.resting && !aAvailable;
}

bool ClosesOnLeave(const BodyTrack& aTrack, PlayerId aLeaving, bool aAvailable)
{
    return aTrack.writer == aLeaving && aAvailable;
}

bool MarksReturn(const ActorRole& aActor)
{
    // The restored root already owns the destination. Until Stand replaces the
    // life, even a fresh request can still name an apparently draggable corpse.
    return !aActor.alive;
}

bool SavesRest(const BodyTrack& aTrack, bool aAvailable)
{
    return aAvailable && aTrack.resting && aTrack.latest.phase == BodyPhase::Loose;
}

bool SavesBody(const BodyTrack& aTrack, bool aAvailable)
{
    return aAvailable && (aTrack.latest.phase == BodyPhase::Loose || aTrack.latest.phase == BodyPhase::Dead);
}

bool SendsToArrival(const BodyTrack& aTrack, bool aFromSave, bool aAvailable)
{
    // A file carries pending loose rests. Publish queued every rest after
    // capture. Live writers and actor copies still need their current pose.
    return aAvailable && (!aFromSave || !aTrack.resting || aTrack.latest.id.life != LifeId{});
}

bool SettingStands(const ModelSetting& aSetting, uint64_t aModel)
{
    // Only 56332 changes the host's model. A replacement gets whatever the
    // engine restored or the cell's scripts set on that new 3D.
    return aSetting.model == aModel;
}

SettingStep DecideSetting(const ModelSetting& aNext, const ModelSetting* apKnown, uint64_t aModel)
{
    if (!ValidSetting(aNext.value) || !aNext.model || aNext.model != aModel || (apKnown && *apKnown == aNext))
        return SettingStep::Ignore;
    return ScriptHolds(aNext.value) ? SettingStep::TakeOver : SettingStep::Apply;
}

bool ScriptHolds(const BodySetting& aSetting)
{
    // Keyframed. No old writer or timeout may move the reference when the script makes it dynamic again.
    return aSetting.motion == 4;
}
} // namespace Coop

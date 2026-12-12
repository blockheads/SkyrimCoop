#include <algorithm>
#include <cmath>
#include <core/rules/Location.h>
#include <movement/rules/Motion.h>
#include <numbers>

namespace Coop
{
bool CanMove(const ActorRole* apActor, ActorLife aBody)
{
    return apActor && apActor->body == aBody && apActor->alive;
}

std::optional<MotionState> RestoreMotion(const ActorRole& aActor, const MotionState& aSaved, PlayerId aHost)
{
    auto sample = aSaved.latest;
    if (sample.body != aActor.body || !ValidLocation(sample.place))
        return {};
    // Loading ends a fall, drag or ride. A body stays where the save placed it.
    sample.action = {};
    return MotionState{sample, aActor.alive ? aActor.owner : aHost, !aActor.alive || aSaved.resting};
}

std::optional<MotionState> DecideDrag(const MotionState* apTrack, const ActorRole* apDragger, PlayerId aSender,
                                      const BodyDrag& aRequest)
{
    if (!apTrack || !apDragger || !apDragger->player || apDragger->owner != aSender ||
        !CanMove(apDragger, aRequest.dragger) || apTrack->latest.body != aRequest.body ||
        apTrack->latest.action != aRequest.seen || apTrack->driver != ActorLife{})
        return {};
    return MotionState{apTrack->latest, aSender, false, aRequest.dragger};
}

std::optional<MotionState> RestBody(const MotionState* apTrack, PlayerId aSender, PlayerId aHost,
                                    const MotionEdit& aEdit)
{
    const auto& sample = aEdit.sample;
    if (!apTrack || aEdit.change != MotionChange::Rest || apTrack->writer != aSender || apTrack->resting ||
        sample.body != apTrack->latest.body || sample.action != apTrack->latest.action ||
        sample.tick < apTrack->latest.tick || sample.place.cell != apTrack->latest.place.cell ||
        !ValidLocation(sample.place))
        return {};
    return MotionState{sample, aHost, true};
}

bool AcceptSample(const MotionState* apTrack, PlayerId aSender, const ActorSample& aPoint)
{
    if (!apTrack || apTrack->resting || apTrack->writer != aSender)
        return false;
    const auto& last = apTrack->latest;
    return last.body == aPoint.body && last.action == aPoint.action && last.tick < aPoint.tick &&
           last.place.cell == aPoint.place.cell && ValidLocation(aPoint.place);
}

std::optional<MotionState> DecideMotion(const ActorRole* apActor, const MotionState* apTrack, PlayerId aSender,
                                        const MotionEdit& aEdit)
{
    const auto& sample = aEdit.sample;
    if (!CanMove(apActor, sample.body) || !ValidLocation(sample.place) ||
        (apTrack ? apTrack->latest.action : ActionId{}) != sample.action)
        return {};
    if (apTrack && (apTrack->latest.body != sample.body || apTrack->latest.tick > sample.tick))
        return {};
    const auto writer = apTrack ? apTrack->writer : apActor->owner;
    if (writer != aSender)
        return {};
    const auto driver = apTrack ? apTrack->driver : ActorLife{};
    switch (aEdit.change)
    {
    case MotionChange::Start:
        if (apTrack && !apTrack->resting)
            return {};
        [[fallthrough]];
    case MotionChange::Teleport:
        return MotionState{sample, writer, false, driver};
    case MotionChange::Rest:
        if (!apTrack || apTrack->resting || sample.place.cell != apTrack->latest.place.cell)
            return {};
        // Standing still ends the sample stream. Only ending the ride releases the driver.
        return MotionState{sample, writer, true, driver};
    }
    return {};
}

std::optional<MotionState> DecideHandoff(const ActorRole* apActor, const ActorRole* apDriver,
                                         const MotionState* apTrack, PlayerId aHost, PlayerId aSender,
                                         const Handoff& aChange)
{
    if (aSender != aHost || !CanMove(apActor, aChange.body) || apActor->player || !CanMove(apDriver, aChange.driver) ||
        !apDriver->player || !apTrack || apTrack->latest.body != aChange.body ||
        apTrack->latest.action != aChange.action || apTrack->driver != ActorLife{})
        return {};
    return MotionState{apTrack->latest, apDriver->owner, false, apDriver->body};
}

std::optional<MotionState> EndDrive(const MotionState& aTrack, ActorLife aLeaving, PlayerId aHost)
{
    if (aTrack.driver != aLeaving)
        return {};
    return MotionState{aTrack.latest, aHost, true};
}

bool PlaceOnReceipt(const MotionState* apPrevious, const MotionState& aNew, PlayerId aHere)
{
    return aNew.writer != aHere || (apPrevious && apPrevious->writer != aNew.writer);
}

PlaybackTime AdvanceClock(PlaybackTime aLast, uint64_t aNow, std::span<const Arrival> aArrivals)
{
    // Keep the last three seconds of jitter. Steer at 85–110% without rewinding a displayed frame.
    uint64_t late{};
    for (const auto& arrival : aArrivals)
        if (arrival.now >= arrival.stamp && aNow >= arrival.now && aNow - arrival.now <= 3000)
            late = std::max(late, arrival.now - arrival.stamp);
    const uint64_t delay = std::min<uint64_t>(late, 340) + 60;
    const auto target = aNow > delay ? aNow - delay : 0;
    if (!aLast.now || (target > aLast.tick && target - aLast.tick > 1000))
        return {aNow, target, delay};
    if (aNow <= aLast.now)
        return aLast;
    const auto dt = aNow - aLast.now;
    const auto tick = std::clamp(target, aLast.tick + dt * 85 / 100, aLast.tick + dt * 110 / 100);
    return {aNow, std::min(tick, aNow), delay};
}

Location Interpolate(const ActorSample& aFirst, const ActorSample& aSecond, uint64_t aTick)
{
    if (aFirst.tick >= aSecond.tick || aFirst.place.cell != aSecond.place.cell)
        return aSecond.place;
    if (aTick <= aFirst.tick)
        return aFirst.place;
    const auto& first = aFirst.place;
    const auto& last = aSecond.place;
    if (first.lying || last.lying)
        return aTick < aSecond.tick ? first : last;

    const auto span = aSecond.tick - aFirst.tick;
    const auto elapsed =
        aTick <= aSecond.tick ? aTick - aFirst.tick : span + std::min({aTick - aSecond.tick, span, uint64_t{100}});
    const float fraction = static_cast<float>(elapsed) / static_cast<float>(span);
    const auto facing = std::min(fraction, 1.f);
    Location place = aTick < aSecond.tick ? first : last;
    place.x = std::lerp(first.x, last.x, fraction);
    place.y = std::lerp(first.y, last.y, fraction);
    place.z = std::lerp(first.z, last.z, first.grounded && last.grounded ? fraction : facing);
    if (aTick < aSecond.tick)
        place.yaw = first.yaw + std::remainder(last.yaw - first.yaw, 2.f * std::numbers::pi_v<float>) * facing;
    place.pitch = std::lerp(first.pitch, last.pitch, facing);
    return ValidLocation(place) ? place : last;
}

TravelStep DecideStep(WorldId aWorld, PlayerId aHere, const MotionState& aTrack, const Representation* apRow,
                      const std::optional<Controller>& aSeen, const Location& aTarget, bool aJump)
{
    if (!apRow || !aSeen || aSeen->key.world != aWorld || aSeen->key.body != aTrack.latest.body ||
        apRow->record.actor.body != aSeen->key.body || !aSeen->key.registration || !aSeen->key.model ||
        (apRow->record.owner != aHere && (!apRow->ready || apRow->binding != aSeen->key)) || aSeen->place == aTarget ||
        (aTarget.lying && !apRow->record.actor.state.dead))
        return TravelStep::Hold;
    if (aTrack.writer == aHere && !aJump)
        return TravelStep::Hold;
    if (aJump || aTrack.resting || aTarget.lying || aSeen->place.cell != aTarget.cell || !aTarget.collides ||
        !aTarget.grounded)
        return TravelStep::Place;
    return TravelStep::Drive;
}
} // namespace Coop

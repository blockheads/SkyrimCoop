#include <algorithm>
#include <cmath>
#include <core/rules/Location.h>
#include <movement/rules/Motion.h>
#include <numbers>

namespace Coop
{
namespace
{
constexpr float kBankSway = 16.f;
constexpr float kSameSpot2 = 0.25f;
// A player's controller and an NPC's rest up to this far apart on one floor.
constexpr float kFloorGap = 4.f;
// 43690 goes this share of the way each second.
constexpr float kFootRate = 15.f;
// A copy is up to two strides behind after a turn. Closing this share a frame, it runs at most a third too fast.
constexpr float kClosing = .15f;
constexpr float kSettling = .25f; // of a copy whose owner stands

float WhereFeetBelong(const FootPlacement& aFeet)
{
    const float share = std::min(kFootRate * aFeet.seconds, 1.f);
    return share > 0.f ? aFeet.from + (aFeet.to - aFeet.from) / share : aFeet.to;
}

float Distance2(float aX, float aY, const Location& aGoal)
{
    return (aGoal.x - aX) * (aGoal.x - aX) + (aGoal.y - aY) * (aGoal.y - aY);
}

bool SameFloor(float aX, float aY, float aZ, const Location& aGoal)
{
    return Distance2(aX, aY, aGoal) < kSameSpot2 && std::abs(aGoal.z - aZ) < kFloorGap;
}
} // namespace

SubjectId NameCell(const CellName& aCell)
{
    if (aCell.form < 0xff000000)
        return SubjectId{aCell.form};
    return aCell.grid ? GeneratedCell(aCell.world, aCell.grid->x, aCell.grid->y) : SubjectId{};
}

SubjectId NamePlace(const CellName& aCell, bool aSky, const CellName* apUnder, float aX, float aY)
{
    if (!aSky)
        return NameCell(aCell);
    if (const auto under = apUnder ? NameCell(*apUnder) : SubjectId{}; under != SubjectId{})
        return under;
    const auto grid = GridOf(aX, aY);
    return grid ? GeneratedCell(aCell.world, grid->x, grid->y) : SubjectId{};
}

LocalStep CopyTranslation(float aX, float aY, float aZ, float aHeading, const std::optional<LocalStep>& aAdvance)
{
    if (aAdvance)
    {
        const float closing = std::hypot(aAdvance->x, aAdvance->y) < kShortStep ? kSettling : kClosing;
        aX = aAdvance->x + (aX - aAdvance->x) * closing;
        aY = aAdvance->y + (aY - aAdvance->y) * closing;
    }
    // A step on the ground has no height (78275), so it never closes a gap to the owner's on one floor.
    else if (SameFloor(aX, aY, aZ, {}))
        return {};
    const auto c = std::cos(aHeading);
    const auto s = std::sin(aHeading);
    return {aX * c - aY * s, aX * s + aY * c, aZ};
}

bool StoppedRide(const Location& aPrevious, const Location& aGoal)
{
    // A horse standing on the bank can bob vertically without leaving its spot.
    return aPrevious.cell == aGoal.cell && aPrevious.grounded && aGoal.grounded && aPrevious.x == aGoal.x &&
           aPrevious.y == aGoal.y;
}

float StandingHeight(const FootPlacement& aFeet, const Location& aGoal)
{
    // On a slope the feet decide. A player in first person has no body to lower, so the goal is too high there.
    return SameFloor(aFeet.x, aFeet.y, aFeet.to, aGoal) && SameFloor(aFeet.x, aFeet.y, WhereFeetBelong(aFeet), aGoal)
               ? aGoal.z
               : aFeet.to;
}

RideHeightResult RideHeight(float aX, float aY, float aZ, const Location& aGoal, bool aStopped)
{
    // This game's horse can still touch the ground.
    if (!aGoal.grounded)
        return {aGoal.z};
    // The horse's controller can clear a rock before the driver. A step this far off the path
    // already requires placement. Keep it out of the picture until the main loop moves the capsule.
    if (Distance2(aX, aY, aGoal) < kPlaceDistance * kPlaceDistance && aZ - aGoal.z > kPlaceDistance)
        return {aGoal.z, true};
    // Both capsules can rest above the feet. Keep the reference at the driver's height without moving the capsule.
    const bool overFeet = aStopped && Distance2(aX, aY, aGoal) < kSameSpot2 && aZ - aGoal.z > kBankSway;
    return {overFeet || SameFloor(aX, aY, aZ, aGoal) ? aGoal.z : aZ};
}

RideHeightResult HeldHeight(DriveKind aKind, bool aInView, float aX, float aY, float aZ, const Location& aGoal)
{
    if (Ridden(aKind))
        return RideHeight(aX, aY, aZ, aGoal, aKind == DriveKind::StoppedRide);
    return {!aInView && SameFloor(aX, aY, aZ, aGoal) ? aGoal.z : aZ};
}

Location PlaceFor(const Location& aTarget, const Controller& aSeen)
{
    auto place = aTarget;
    place.collides &= !aSeen.seated;
    return place;
}

uint64_t SampleInterval(const ActorRecord* apActor, const Location& aPlace, std::span<const Location> aPlayers,
                        bool aActive)
{
    if (!apActor || apActor->player || aActive || apActor->actor.state.drawn || apActor->actor.state.blocking ||
        !aPlace.grounded || !aPlace.collides || aPlayers.empty())
        return 16;
    // Half an exterior cell gives several seconds of approach. A large interior gets the
    // same radius. Coordinates from an unrelated world can only add detail.
    for (const auto& player : aPlayers)
        if (std::hypot(player.x - aPlace.x, player.y - aPlace.y) <= 2048.f)
            return 16;
    return 50;
}

std::optional<MovementReport> RecordMovement(ActorLife aBody, PlayerId aHere, const MotionState* apTrack,
                                             const std::optional<MovementReport>& aLast, const Location& aPlace,
                                             uint64_t aNow, uint64_t aInterval, std::optional<bool> aJump)
{
    if (!ValidLocation(aPlace) || (apTrack && (apTrack->writer != aHere || apTrack->latest.body != aBody)))
        return {};
    const auto action = apTrack ? apTrack->latest.action : ActionId{};
    const ActorSample sample{aBody, action, aNow, aPlace};
    const bool same = aLast && aLast->sample.body == aBody && aLast->sample.action == action;
    // A reliable start, teleport or rest changes the action. Wait for its echo before sending again.
    if (same && aLast->edit)
        return {};
    if (!apTrack)
        return MovementReport{sample, MotionChange::Start};
    const auto& previous = same ? aLast->sample : apTrack->latest;
    if (aNow <= previous.tick)
        return {};
    const auto& from = previous.place;
    if (!Adjoins(from, aPlace, false) || (aJump ? *aJump : ArrivesAt(from, aPlace)))
        return MovementReport{sample, MotionChange::Teleport};
    if (from == aPlace)
    {
        if (apTrack->resting)
            return {};
        const auto quiet = same && aLast->quietSince ? aLast->quietSince : previous.tick;
        if (aNow - quiet >= 100)
            return MovementReport{sample, MotionChange::Rest};
        // A second identical point stops prediction before the reliable resting interval ends.
        if (same && !aLast->quietSince && aNow - previous.tick >= aInterval)
            return MovementReport{sample, {}, previous.tick};
        return {};
    }
    if (apTrack->resting)
        return MovementReport{sample, MotionChange::Start};
    if (aNow - previous.tick < aInterval)
        return {};
    return MovementReport{sample, {}};
}

std::optional<MovementReport> RecordFall(PlayerId aHere, const MotionState& aTrack,
                                         const std::optional<MovementReport>& aLast, const Location& aPlace,
                                         uint64_t aNow, bool aIndoors)
{
    const auto& first = aTrack.latest;
    if (aTrack.writer != aHere || aTrack.resting || aTrack.driver != ActorLife{} || !aPlace.lying ||
        !ValidLocation(aPlace) || !Adjoins(first.place, aPlace, aIndoors) || aNow <= first.tick)
        return {};
    const ActorSample sample{first.body, first.action, aNow, aPlace};
    // The blow can precede the ragdoll. Start the quiet interval at its first real observation.
    if (!aLast || aLast->sample.body != first.body || aLast->sample.action != first.action)
        return MovementReport{sample, {}};
    const auto& previous = aLast->sample;
    if (aLast->edit || aNow <= previous.tick || aNow - previous.tick < 16)
        return {};
    if (!Reached(previous.place, aPlace))
        return MovementReport{sample, {}};
    // The top of a bounce or a slow slide can look still for several frames.
    constexpr uint64_t kQuietMs = 1000;
    if (aNow - previous.tick < kQuietMs)
        return {};
    return MovementReport{sample, MotionChange::Rest};
}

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
    sample.tick = 0;
    // The leader's marker has no ragdoll flag. A dead passenger still needs body placement.
    if (aActor.player && !aActor.alive)
        sample.place.lying = true;
    return MotionState{sample, aActor.alive ? aActor.owner : aHost, !aActor.alive || aSaved.resting};
}

namespace
{
ActorSample InheritPose(const MotionState& aPrevious, PlayerId aWriter)
{
    auto sample = aPrevious.latest;
    if (aPrevious.writer != aWriter)
        sample.tick = 0;
    return sample;
}
} // namespace

std::optional<MotionState> RestBody(const MotionState* apTrack, PlayerId aSender, PlayerId aHost,
                                    const MotionEdit& aEdit, bool aIndoors)
{
    const auto& sample = aEdit.sample;
    if (!apTrack || aEdit.change != MotionChange::Rest || apTrack->writer != aSender || apTrack->resting ||
        sample.body != apTrack->latest.body || sample.action != apTrack->latest.action ||
        sample.tick < apTrack->latest.tick || !Adjoins(apTrack->latest.place, sample.place, aIndoors) ||
        !ValidLocation(sample.place))
        return {};
    auto rest = sample;
    if (aSender != aHost)
        rest.tick = 0;
    return MotionState{rest, aHost, true};
}

bool AcceptMotion(const MotionState* apTrack, const MotionState& aState)
{
    // Host actions order grants, jumps and snapshots. Writer ticks can restart on every handoff.
    return !apTrack || apTrack->latest.action < aState.latest.action;
}

bool AcceptSample(const MotionState* apTrack, PlayerId aSender, const ActorSample& aPoint, bool aIndoors)
{
    if (!apTrack || apTrack->resting || apTrack->writer != aSender)
        return false;
    const auto& last = apTrack->latest;
    return last.body == aPoint.body && last.action == aPoint.action && last.tick < aPoint.tick &&
           Adjoins(last.place, aPoint.place, aIndoors) && ValidLocation(aPoint.place);
}

std::optional<MotionState> DecideMotion(const ActorRole* apActor, const MotionState* apTrack, PlayerId aSender,
                                        const MotionEdit& aEdit, bool aIndoors)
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
        if (!apTrack || apTrack->resting || !Adjoins(apTrack->latest.place, sample.place, aIndoors))
            return {};
        // Standing still ends the sample stream. Only ending the ride releases the driver.
        return MotionState{sample, writer, true, driver};
    }
    return {};
}

std::optional<MotionState> DecideHandoff(const ActorRole& aHorse, const ActorRole& aDriver,
                                         const MotionState& aTrack)
{
    if (!aHorse.alive || aHorse.player || !aDriver.alive || !aDriver.player || aTrack.latest.body != aHorse.body ||
        aTrack.driver != ActorLife{})
        return {};
    return MotionState{InheritPose(aTrack, aDriver.owner), aDriver.owner, false, aDriver.body};
}

std::optional<MotionState> EndDrive(const MotionState& aTrack, ActorLife aLeaving, PlayerId aHost)
{
    if (aTrack.driver != aLeaving)
        return {};
    return MotionState{InheritPose(aTrack, aHost), aHost, true};
}

bool FollowsInPair(const MotionState& aTrack, PlayerId aHere, bool aDead)
{
    return aTrack.writer != aHere && !aDead;
}

bool KeepsToClip(bool aPaired, bool aSlides)
{
    return aPaired && !aSlides;
}

bool PlaceFall(const MotionState& aState, PlayerId aHere, bool aPending)
{
    // Only a reliable change can arm one placement. A sample updates the last known
    // position for a disconnect or drag, without pulling a moving ragdoll off its solver.
    return aPending && aState.latest.place.lying && aState.driver == ActorLife{} &&
           (aState.writer != aHere || aState.resting);
}

bool PlaceOnReceipt(const MotionState* apPrevious, const MotionState& aNew, PlayerId aHere)
{
    return aNew.writer != aHere || (apPrevious && apPrevious->writer != aNew.writer) ||
           (aNew.resting && !aNew.latest.tick && aNew.latest.place.lying);
}

PlaceCall CallFor(const Location& aFrom, const Location& aTo, bool aBorder, bool aModel)
{
    return aFrom.cell == aTo.cell || (aBorder && aModel) ? PlaceCall::SetPosition : PlaceCall::MoveTo;
}

bool ArrivesAt(const Location& aFrom, const Location& aTo, bool aBorder)
{
    return (aFrom.cell != aTo.cell && !aBorder) ||
           std::hypot(aFrom.x - aTo.x, aFrom.y - aTo.y, aFrom.z - aTo.z) > kPlaceDistance;
}

bool LeavingSeat(const PassengerSeat& aSeat, ActorLife aRider, const Location& aPlace, uint64_t aNow)
{
    // A passenger can stand on the horse for half a second before falling. The copy
    // follows that path until the landing. A blocked exit on a ledge must also expire.
    if (aSeat.rider != aRider || aSeat.place.cell != aPlace.cell || aPlace.lying || aNow < aSeat.tick ||
        aNow - aSeat.tick >= 2000)
        return false;
    return !aPlace.grounded || !ArrivesAt(aSeat.place, aPlace);
}

std::optional<MotionState> StandUp(const MotionState* apTrack, PlayerId aHere, const BodySample& aStanding)
{
    if (!apTrack || apTrack->writer == aHere || apTrack->latest.body != ActorLife{aStanding.id.subject, aStanding.id.life})
        return {};
    auto state = *apTrack;
    state.latest.place = aStanding.root;
    state.latest.place.lying = false;
    return state;
}

bool Reached(const Location& aSeen, const Location& aGoal)
{
    // A warp cannot set the controller's ground contact. Havok also rounds its final position.
    return aSeen.cell == aGoal.cell && std::hypot(aSeen.x - aGoal.x, aSeen.y - aGoal.y, aSeen.z - aGoal.z) < 0.5f;
}

bool StandsAt(const std::optional<Controller>& aSeen, const ActorKey& aKey, const Location& aTarget, bool aBorder,
              bool aHeld)
{
    return aSeen && (aSeen->controller || !aHeld) && aSeen->key.SameModel(aKey) &&
           !ArrivesAt(aSeen->place, aTarget, aBorder);
}

Location Interpolate(const ActorSample& aFirst, const ActorSample& aSecond, uint64_t aTick)
{
    if (aFirst.tick >= aSecond.tick || !Adjoins(aFirst.place, aSecond.place, false))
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
    {
        // The grounded controller cannot lift a capsule. Place from the first frame of takeoff.
        place.grounded = first.grounded && last.grounded;
        place.yaw = first.yaw + std::remainder(last.yaw - first.yaw, 2.f * std::numbers::pi_v<float>) * facing;
    }
    place.pitch = std::lerp(first.pitch, last.pitch, facing);
    place.cell = GridOf(place.x, place.y) == GridOf(first.x, first.y) ? first.cell : last.cell;
    return ValidLocation(place) ? place : last;
}

TravelStep DecideStep(WorldId aWorld, PlayerId aHere, const MotionState& aTrack, const Representation* apRow,
                      const std::optional<Controller>& aSeen, const Location& aTarget, bool aJump, bool aBorder)
{
    if (!apRow || !aSeen || aSeen->key.world != aWorld || aSeen->key.body != aTrack.latest.body ||
        apRow->record.actor.body != aSeen->key.body || !aSeen->key.form ||
        (apRow->record.owner != aHere && apRow->binding != aSeen->key) ||
        aTarget.lying || apRow->record.actor.state.dead)
        return TravelStep::Hold;
    if (aTrack.writer == aHere && !aJump)
        return TravelStep::Hold;
    const auto& at = aSeen->place;
    if (!aSeen->key.registration)
    {
        // This game's own horse unloaded while a guest rode it away. It has a place to go and no graph.
        auto named = at;
        if (named.cell == SubjectId{})
            named.cell = aTarget.cell;
        const bool there = Reached(named, aTarget);
        return apRow->record.owner == aHere && !aSeen->key.model && aJump && !there ? TravelStep::Place
                                                                                  : TravelStep::Hold;
    }
    // Moving back to an attached cell is what lets Skyrim build the next model.
    if (at.cell != aTarget.cell && (!aSeen->key.model || !aBorder))
        return TravelStep::Place;
    if (!aSeen->key.model)
        return TravelStep::Hold;
    if (aTrack.driver != ActorLife{} && aTrack.writer != aHere && aTarget.collides && !aTarget.grounded &&
        !aSeen->ragdolled)
        return TravelStep::AirborneRide;
    // It gets up where its owner stands. Placing it now would carry the rising body down to the floor.
    constexpr float kSameSpot = 16.f;
    const bool rising = aSeen->ragdolled && std::hypot(at.x - aTarget.x, at.y - aTarget.y) < kSameSpot;
    const bool places =
        aJump || aSeen->earlyClimb || (at.collides && !aTarget.collides) || ArrivesAt(at, aTarget, aBorder);
    if (places && !rising)
        return TravelStep::Place;
    if (!aTarget.collides || !aTarget.grounded)
        return places || at == aTarget ? TravelStep::Hold : TravelStep::Place;
    // Even at rest the capsule has to step to push a held object.
    return TravelStep::Drive;
}
} // namespace Coop

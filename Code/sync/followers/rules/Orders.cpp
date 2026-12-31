#include <cmath>
#include <followers/rules/Orders.h>
#include <limits>

namespace Coop
{
bool IsFollower(const Companion& aActor)
{
    return aActor.ref.form && aActor.ref.form != kPlayerRef && aActor.ref.base && aActor.ref.handle &&
           aActor.teammate && !aActor.dead && !aActor.mount && !aActor.commanded;
}

const Leader* FollowWhom(std::span<const Leader> aParty, CharacterId aPreferred, PlayerId aHost,
                         const Destination& aFrom)
{
    const Leader* fallback = nullptr;
    float nearest = 0.f;
    for (const auto& player : aParty)
    {
        if (!player.alive || !player.handle)
            continue;
        if (aPreferred != CharacterId{} && player.character == aPreferred)
            return &player;
        if (fallback && fallback->player == aHost)
            continue;
        const auto& to = player.place;
        const auto distance =
            aFrom.space != to.space || (!to.space && aFrom.place.cell != to.place.cell)
                ? std::numeric_limits<float>::max()
                : std::hypot(aFrom.place.x - to.place.x, aFrom.place.y - to.place.y, aFrom.place.z - to.place.z);
        if (!fallback || player.player == aHost || distance < nearest)
        {
            fallback = &player;
            nearest = distance;
        }
    }
    return fallback;
}

bool StoryFollow(const Companion& aActor, uint32_t aPackage)
{
    return aPackage && aActor.package == aPackage && aActor.ref.handle && aActor.ref.base && aActor.active &&
           !aActor.teammate && !aActor.commanded && !aActor.mount && !aActor.dead && !aActor.disabled;
}

const Leader* SeekPlayer(std::span<const Leader> aParty, ActorLife aChosen, const Destination& aFrom)
{
    for (const auto& player : aParty)
        if (player.alive && player.handle && player.body == aChosen)
            return &player;
    // No deed, order or host preference. The serial roster breaks distance ties.
    return FollowWhom(aParty, {}, {}, aFrom);
}

CharacterId FollowOrder(const FollowerEvent& aEvent, const Companion& aActor, std::span<const Leader> aParty)
{
    if (aEvent.handle != aActor.ref.handle || aEvent.form != aActor.ref.form || aEvent.cause.judging ||
        (aEvent.write != FollowerWrite::Recruit && aEvent.write != FollowerWrite::Follow))
        return {};
    for (const auto& player : aParty)
        if (player.player == aEvent.cause.player && player.body == aEvent.cause.character && player.alive)
            return player.character;
    return {};
}

bool RequestActivation(const Companion& aActor)
{
    // Leave search and riding to their own paths. A script may recruit through OnActivate alone.
    return aActor.active && !aActor.dead && !aActor.disabled && !aActor.commanded && !aActor.mount &&
           !aActor.combat && !aActor.ridden;
}

bool KeepsLocalPress(const Companion& aActor)
{
    // The presser's own game starts the talk. The host's scripts get the press as well.
    return aActor.talks;
}

bool AcceptPress(const FollowerRequest& aRequest, uint64_t aPrevious, ActorFacts aPlayer, ActorFacts aTarget,
                 PlayerId aHost)
{
    const auto& press = aRequest.press;
    return press.number > aPrevious && aPlayer.player && aPlayer.alive && aPlayer.body == press.player &&
           aPlayer.owner == aRequest.sender && !aTarget.player && aTarget.alive && aTarget.body == press.target &&
           aTarget.owner == aHost && !aTarget.use;
}

uint32_t ProvenFollow(const Companion& aActor, uint32_t aProvenPackage, uint32_t aSkyrimPlayer)
{
    // A start during a load comes before input is accepted. Only a follow procedure writes followTarget.
    if (aProvenPackage || !IsFollower(aActor) || !aSkyrimPlayer || aActor.target != aSkyrimPlayer)
        return aProvenPackage;
    return aActor.package;
}

bool RestartFollow(const Companion& aActor, uint32_t aProvenPackage, uint32_t aDesired)
{
    // The procedure caches the handle, including after a load. Never reset a favour or a combat package.
    return aDesired && aActor.target != aDesired && !aActor.combat && !aActor.favor && !aActor.disabled &&
           !aActor.waiting && aActor.package &&
           (IsFollower(aActor) ? aActor.follow || aActor.package == aProvenPackage
                               : StoryFollow(aActor, aProvenPackage));
}

FollowStep NextFollow(const Companion& aActor, uint32_t aProvenPackage, uint32_t aDesired, bool aChanged,
                      FollowRetry aRetry, uint64_t aNow)
{
    if (!aDesired || aActor.target == aDesired)
        return {};
    // A target can legitimately be empty at rest. Only a change opens a short retry window.
    if (aChanged)
        aRetry = {aNow, 3};
    if (!aRetry.remaining || aNow < aRetry.due)
        return {false, aRetry};
    return {RestartFollow(aActor, aProvenPackage, aDesired), {aNow + 1000, aRetry.remaining - 1}};
}

Destination CompanionSpot(Destination aArrival, uint32_t aSlot)
{
    // Skyrim brings them behind the player (37434). Leave the centre clear for the party and its riders.
    auto& point = aArrival.place;
    const auto row = 1 + aSlot / 3;
    const float back = 160.f * static_cast<float>(row);
    const float side = aSlot % 3 == 0 ? 0.f : aSlot % 3 == 1 ? -160.f : 160.f;
    point.x += side * std::cos(point.yaw) - back * std::sin(point.yaw);
    point.y -= side * std::sin(point.yaw) + back * std::cos(point.yaw);
    return aArrival;
}

bool BringAlong(const Companion& aActor, bool aHorse, const Destination& aArrival)
{
    if (aActor.dead || aActor.disabled || aActor.commanded || aActor.ridden)
        return false;
    if (aHorse ? !aActor.mount || !aActor.owned : !IsFollower(aActor) || aActor.waiting)
        return false;
    // Vanilla can already have warped it behind the party, even before our arrival report.
    const auto& from = aActor.place;
    return from.space != aArrival.space || (!from.space && from.place.cell != aArrival.place.cell) ||
           std::hypot(from.place.x - aArrival.place.x, from.place.y - aArrival.place.y,
                      from.place.z - aArrival.place.z) > 1024.f;
}
} // namespace Coop

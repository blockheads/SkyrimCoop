#include <algorithm>
#include <cmath>
#include <death/rules/Recovery.h>
#include <limits>

namespace Coop
{
PartyCensus CountParty(std::span<const PartyLife> aParty, bool aWiped)
{
    PartyCensus census;
    bool alive = false;
    for (const auto& member : aParty)
        if (member.alive)
        {
            alive = true;
            census.fighting |= member.fighting;
            if (member.place)
                census.standing.push_back({member.player, member.place});
        }
    // A loading survivor is still alive. Only replacing the world ends a wipe.
    census.wiped = aWiped || (!alive && !aParty.empty());
    return census;
}

bool PartyFell(bool aWiped, size_t aDown, size_t aPlaying)
{
    return aWiped || (aDown && aDown == aPlaying);
}

RecoveryClock AdvanceRecovery(RecoveryClock aClock, uint64_t aNow, bool aFighting, bool aPaused)
{
    if (aFighting)
        return {};
    if (aPaused)
        aClock.previous.reset();
    else
    {
        if (aClock.previous && aNow >= *aClock.previous)
        {
            const auto elapsed = aNow - *aClock.previous;
            aClock.remaining = elapsed >= aClock.remaining ? 0 : aClock.remaining - static_cast<uint32_t>(elapsed);
        }
        aClock.previous = aNow;
    }
    return aClock;
}

PlayerId ChooseSurvivor(PlayerId aHost, const std::optional<Destination>& aFrom, std::span<const Survivor> aChoices)
{
    PlayerId selected{};
    double nearest = std::numeric_limits<double>::infinity();
    for (const auto& choice : aChoices)
    {
        double distance = std::numeric_limits<double>::infinity();
        if (aFrom && choice.place && aFrom->space == choice.place->space &&
            (aFrom->space || aFrom->place.cell == choice.place->place.cell))
        {
            const auto& here = aFrom->place;
            const auto& there = choice.place->place;
            const auto delta = [](float aFirst, float aSecond) {
                return static_cast<double>(aFirst) - static_cast<double>(aSecond);
            };
            distance = std::hypot(delta(here.x, there.x), delta(here.y, there.y), delta(here.z, there.z));
        }
        if (selected == PlayerId{} || distance < nearest || (distance == nearest && choice.player == aHost))
        {
            nearest = distance;
            selected = choice.player;
        }
    }
    return selected;
}

Recovery DescribeRecovery(ActorLife aBody, const RecoveryClock& aClock, bool aCombat, bool aWiped)
{
    using enum RecoveryStage;
    if (aWiped)
        return {aBody, Wiped};
    if (aCombat)
        return {aBody, Fighting};
    if (!aClock.remaining)
        return {aBody, Returning};
    return {aBody, Counting, (aClock.remaining + 999) / 1000};
}

RecoveryStep DecideRecovery(const Recovery& aStatus, const PartyLife& aPlayer, std::span<const Survivor> aStanding,
                            bool aPaused)
{
    using enum RecoveryStep;
    if (aPlayer.alive || aPlayer.body != aStatus.body)
        return Wait;
    const auto& trip = aPlayer.returning;
    if (aStatus.stage != RecoveryStage::Returning)
        return trip ? Cancel : Wait;
    if (aPaused)
        return Wait;
    if (!trip)
        return aPlayer.place && !aStanding.empty() ? Travel : Wait;
    const auto anchor = std::ranges::find(aStanding, trip->move.leader, &Survivor::player);
    if (anchor == aStanding.end())
        return Cancel;
    return trip->landed ? Stand : Wait;
}

std::optional<ActorLife> NextLife(ActorLife aBody)
{
    if (aBody.life == LifeId{UINT32_MAX})
        return {};
    return ActorLife{aBody.actor, LifeId{static_cast<uint32_t>(aBody.life) + 1}};
}
} // namespace Coop

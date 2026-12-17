#include <algorithm>
#include <cmath>
#include <death/rules/Recovery.h>
#include <limits>

namespace Coop
{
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
    // A landed return already stood the player up on its own game: only its next life is left to give.
    if (trip && trip->landed)
        return aPaused ? Wait : Stand;
    if (aStatus.stage != RecoveryStage::Returning)
        return trip ? Cancel : Wait;
    if (aPaused)
        return Wait;
    if (!trip)
        return aPlayer.place && !aStanding.empty() ? Travel : Wait;
    const auto anchor = std::ranges::find(aStanding, trip->move.leader, &Survivor::player);
    return anchor == aStanding.end() ? Cancel : Wait;
}

bool StandsUp(const PartyLife& aMember)
{
    return !aMember.alive && aMember.returning && aMember.returning->landed;
}

bool DecideWiped(bool aWiped, std::span<const PartyLife> aParty)
{
    if (std::ranges::any_of(aParty, StandsUp))
        return false;
    return aWiped || (!aParty.empty() && std::ranges::none_of(aParty, &PartyLife::alive));
}

std::optional<ActorLife> NextLife(ActorLife aBody)
{
    if (aBody.life == LifeId{UINT32_MAX})
        return {};
    return ActorLife{aBody.actor, LifeId{static_cast<uint32_t>(aBody.life) + 1}};
}
} // namespace Coop

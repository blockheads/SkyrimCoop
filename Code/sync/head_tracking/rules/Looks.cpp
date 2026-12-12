#include <cmath>
#include <head_tracking/rules/Looks.h>

namespace Coop
{
ActorLife ChooseGlance(std::span<const GlanceCandidate> aPlayers, ActorLife aHeld)
{
    const GlanceCandidate* best{};
    for (const auto& player : aPlayers)
    {
        if (!player.eligible || !std::isfinite(player.distance) || player.distance < 0)
            continue;
        if (!best || player.distance < best->distance || (player.distance == best->distance && player.body == aHeld))
            best = &player;
    }
    return best ? best->body : ActorLife{};
}

bool AskLookDetection(bool aCopy)
{
    return !aCopy;
}

bool LoseDefault(bool aPlayer, bool aDetected, bool aTalking, bool aGreeting, bool aPackage)
{
    return aPlayer && !aDetected && !aTalking && !aGreeting && !aPackage;
}

bool ProjectGlance(const HeadObservation& aSeen)
{
    if (aSeen.dead || !aSeen.canPick || !(aSeen.firstPerson || aSeen.distant))
        return false;
    for (size_t i = 1; i < aSeen.slots.size(); ++i)
        if (aSeen.slots[i])
            return false;
    return true;
}

Gaze SelectLook(const HeadObservation& aSeen, const Gaze& aProjected)
{
    if (aSeen.dead)
        return {};
    for (size_t i = aSeen.slots.size(); i-- > 1;)
    {
        if (!aSeen.slots[i])
            continue;
        if (i == 2 && aSeen.choseDefault && aSeen.slots[0])
            break;
        auto gaze = *aSeen.slots[i];
        gaze.slot = static_cast<uint8_t>(i);
        return gaze;
    }
    if (ProjectGlance(aSeen))
    {
        if (aProjected.target || aProjected.marker)
            return aProjected;
        if (aSeen.firstPerson)
            return {.aiming = true};
        return {};
    }
    return aSeen.hidden ? Gaze{} : aSeen.slots[0].value_or(Gaze{});
}

bool ShowLook(const ActorRecord& aSource, const CopyView& aView)
{
    const auto& state = aSource.actor.state;
    if (aSource.owner == aView.here || state.dead)
        return false;
    const auto& look = state.gaze;
    if (!look.target)
        return look.marker || look.aiming;
    const auto target = aView.actors.find(look.target->actor);
    if (*look.target == aView.local)
        return target == aView.actors.end() || !target->second.record.actor.state.dead;
    if (target == aView.actors.end() || target->second.record.actor.body != *look.target)
        return false;
    const auto& row = target->second;
    return (!row.record.player || !row.record.actor.state.dead) &&
           (row.record.owner == aView.here || (row.ready && row.binding && row.binding->body == *look.target));
}
} // namespace Coop

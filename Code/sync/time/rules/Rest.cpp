#include <algorithm>
#include <cmath>
#include <time/rules/Clock.h>
#include <time/rules/Rest.h>

namespace Coop
{
namespace
{
bool Fighting(const ClockParty& aParty, std::span<const RestActor> aActors)
{
    return std::ranges::any_of(aActors, [&](const RestActor& aActor) {
        const auto member = aParty.find(aActor.player);
        if (member == aParty.end() || !aActor.alive)
            return false;
        const auto reported = member->second.localCombat;
        return aActor.fighting || (reported != ActorLife{} && reported == aActor.body);
    });
}

std::string_view CombatRefusal(bool aSleep)
{
    return aSleep ? "You cannot sleep while the party is in combat." : "You cannot wait while the party is in combat.";
}
} // namespace

bool ValidHours(double aHours)
{
    return aHours >= 1 && aHours <= 24 && std::floor(aHours) == aHours;
}

RestReply DecideRest(const ClockParty& aParty, const RestState* apRest, PlayerId aSender, const RestInput& aRequest,
                     std::span<const RestActor> aActors)
{
    const auto member = aParty.find(aSender);
    if (member == aParty.end() || !aRequest.id)
        return {RestDecision::Ignore};
    if (aRequest.action == RestAction::Start)
    {
        if (aRequest.id <= member->second.choice)
            return {RestDecision::Ignore};
        if (apRest)
            return {RestDecision::Refuse,
                    apRest->sleep ? "The party already chose to sleep." : "The party already chose to wait."};
        if (!ValidHours(aRequest.hours))
            return {RestDecision::Refuse, "Choose between 1 and 24 hours."};
        if (Fighting(aParty, aActors))
            return {RestDecision::Refuse, CombatRefusal(aRequest.sleep)};
        return {RestDecision::Open};
    }
    if (!apRest)
        return {RestDecision::Ignore};
    if (aRequest.action == RestAction::Withdraw)
        return {aSender == apRest->starter && aRequest.id == apRest->choice ? RestDecision::Interrupt
                                                                           : RestDecision::Ignore};
    if (ActionId{aRequest.id} != apRest->id)
        return {RestDecision::Ignore};
    if (aRequest.action == RestAction::Cancel)
        return {RestDecision::Interrupt};
    if (aRequest.action == RestAction::Ready && apRest->phase == RestPhase::Opening)
        return {RestDecision::Ready};
    return {RestDecision::Ignore};
}

RestUpdate NextRest(const ClockParty& aParty, const RestState& aRest, uint64_t aIdleMs, bool aInterrupted,
                    std::span<const RestActor> aActors)
{
    if (aInterrupted || !aRest.remaining)
        return {RestPhase::Finished};
    if (aRest.phase == RestPhase::Running)
        return {aIdleMs >= 15000 ? RestPhase::Finished : RestPhase::Running};
    if (Fighting(aParty, aActors))
        return {RestPhase::Finished, CombatRefusal(aRest.sleep)};
    // A movie gets a short chance to open on every game. No menu has a veto, including the host's.
    const bool together = std::ranges::all_of(aParty, [](const auto& aMember) { return aMember.second.ready; });
    return {together || aIdleMs >= 2000 ? RestPhase::Running : RestPhase::Opening};
}

bool DriveRest(const RestCounter& aCounter, uint64_t aNow, uint64_t aDue, bool aInterrupted)
{
    return aCounter.manual && aCounter.remaining && !aInterrupted && aNow >= aDue;
}

uint64_t NextStepAt(uint64_t aNow, uint32_t aBefore, uint32_t aAfter)
{
    // 52486 ticks once per frame after the first second, resetting only when the slider loses an hour.
    return (aBefore + 3599) / 3600 > (aAfter + 3599) / 3600 ? aNow + 1000 : aNow;
}

bool AcceptRest(const RestState* apOpen, const RestState& aReport)
{
    if (aReport.id == ActionId{} || !ValidHours(aReport.hours) || !ValidClock(aReport.calendar))
        return false;
    if (aReport.phase == RestPhase::Opening)
        return !apOpen && aReport.remaining == aReport.hours * 3600;
    if (!apOpen || apOpen->id != aReport.id || apOpen->hours != aReport.hours || apOpen->sleep != aReport.sleep ||
        aReport.remaining > apOpen->remaining)
        return false;
    return aReport.phase == RestPhase::Finished || aReport.phase == RestPhase::Running;
}

bool FollowRest(const RestState& aRest, uint32_t aPlayedTo)
{
    // A cancel can carry the last native step before its ordinary progress notice was published.
    return aRest.remaining < aPlayedTo;
}
} // namespace Coop

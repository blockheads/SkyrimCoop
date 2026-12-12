#include <algorithm>
#include <cmath>
#include <time/rules/Clock.h>
#include <time/rules/Rest.h>

namespace Coop
{
namespace
{
bool Fighting(const ClockParty& aParty)
{
    return std::ranges::any_of(aParty, [](const auto& aMember) { return aMember.second.combat; });
}
} // namespace

bool ValidHours(double aHours)
{
    return aHours >= 1 && aHours <= 24 && std::floor(aHours) == aHours;
}

RestDecision DecideRest(const ClockParty& aParty, const RestState* apRest, PlayerId aSender, const RestInput& aRequest)
{
    const auto member = aParty.find(aSender);
    if (member == aParty.end() || !aRequest.id)
        return RestDecision::Ignore;
    if (aRequest.action == RestAction::Start)
    {
        if (aRequest.id <= member->second.choice)
            return RestDecision::Ignore;
        if (apRest || !ValidHours(aRequest.hours) || Fighting(aParty))
            return RestDecision::Refuse;
        return RestDecision::Open;
    }
    if (!apRest)
        return RestDecision::Ignore;
    if (aRequest.action == RestAction::Withdraw)
        return aSender == apRest->starter && aRequest.id == apRest->choice ? RestDecision::Interrupt
                                                                          : RestDecision::Ignore;
    if (ActionId{aRequest.id} != apRest->id)
        return RestDecision::Ignore;
    if (aRequest.action == RestAction::Cancel)
        return RestDecision::Interrupt;
    if (aRequest.action == RestAction::Ready && apRest->phase == RestPhase::Opening)
        return RestDecision::Ready;
    return RestDecision::Ignore;
}

RestPhase NextRest(const ClockParty& aParty, PlayerId aHost, const RestState& aRest, uint64_t aIdleMs,
                   bool aInterrupted)
{
    if (aInterrupted || !aRest.remaining || aIdleMs >= 15000)
        return RestPhase::Finished;
    if (aRest.phase == RestPhase::Running)
        return RestPhase::Running;
    if (Fighting(aParty))
        return RestPhase::Finished;
    // Only the host's menu is required to drive the clock. Give the others time to open together.
    const auto host = aParty.find(aHost);
    if (host == aParty.end() || !host->second.ready)
        return RestPhase::Opening;
    const bool together = std::ranges::all_of(aParty, [](const auto& aMember) { return aMember.second.ready; });
    return together || aIdleMs >= 2000 ? RestPhase::Running : RestPhase::Opening;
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

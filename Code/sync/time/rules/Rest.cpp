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

RestMenu RestMenu::Read(WaitMode aMode)
{
    return {.request = aMode == WaitMode::Idle,
            .resting = aMode != WaitMode::Idle && aMode != WaitMode::Closing,
            .suppressUpdate = aMode != WaitMode::Idle && aMode != WaitMode::Driving,
            .shared = aMode != WaitMode::Idle && aMode != WaitMode::Requested,
            .pauseSlider = aMode == WaitMode::Opening,
            .count = aMode == WaitMode::Driving || aMode == WaitMode::Manual,
            .manual = aMode == WaitMode::Manual};
}

RestStart RestStart::Decide(bool aDrive, bool aMovieActive)
{
    if (!aDrive)
        return {WaitMode::Following, !aMovieActive};
    return {aMovieActive ? WaitMode::Driving : WaitMode::Manual, !aMovieActive};
}

std::optional<RestProgress> RestProgress::Decide(uint32_t aSeconds, uint32_t aRemaining, float aScale)
{
    if (aSeconds <= aRemaining)
        return {};
    const auto elapsed = aSeconds - aRemaining;
    return RestProgress{aScale > 0 ? static_cast<float>(elapsed) / aScale : 0.f,
                        (aRemaining + 3599) / 3600, !aRemaining};
}

RestEnd RestEnd::Decide(WaitMode aMode, uint32_t aSeconds, bool aMenu, bool aWithoutMenu)
{
    const bool running = aMode == WaitMode::Driving || aMode == WaitMode::Manual || aMode == WaitMode::Following;
    return {running && aSeconds, aMenu || aMode == WaitMode::Opening || aWithoutMenu};
}

uint32_t ElapsedRest(const std::optional<RestState>& aRest, std::optional<RestCounter> aCounter)
{
    return aRest && aCounter && aCounter->remaining < aRest->remaining ? aRest->remaining - aCounter->remaining : 0;
}

RestTick CountdownRest(const ClockParty& aParty, const RestState& aRest, bool aOpened, bool aInterrupted,
    uint64_t aSince, uint64_t aNext, uint64_t aNow, std::optional<RestCounter> aCounter, const TimeModel& aCalendar,
    std::span<const RestActor> aActors)
{
    RestTick tick{aRest, aOpened ? aSince : aNow, aNext};
    auto& rest = tick.state;
    if (aCounter && aCounter->remaining < rest.remaining)
    {
        rest.remaining = aCounter->remaining;
        tick.next = NextStepAt(aNow, aRest.remaining, rest.remaining);
        tick.since = aNow;
    }
    const auto [phase, refusal] = NextRest(aParty, rest, aNow - std::min(tick.since, aNow), aInterrupted, aActors);
    if (phase == RestPhase::Running && rest.phase == RestPhase::Opening)
        tick.next = aNow + 1000;
    if (aOpened && phase == rest.phase && aRest.remaining == rest.remaining)
        return tick;
    tick.since = aNow;
    tick.finished = phase == RestPhase::Finished;
    tick.refusal = refusal;
    tick.delivery = !aOpened && tick.finished ? RestDelivery::Private : RestDelivery::Broadcast;
    rest.calendar = aCalendar;
    rest.phase = tick.delivery == RestDelivery::Private ? RestPhase::Refused : phase;
    return tick;
}

bool StartRestChoice(bool aPlaying, uint64_t aPending, const std::optional<RestState>& aRest, RestChoice aChoice)
{
    return aPlaying && !aPending && !aRest && ValidHours(aChoice.hours);
}

std::optional<RestInput> CancelChoice(const std::optional<RestState>& aRest, uint64_t aPending)
{
    if (aRest)
        return RestInput{RestAction::Cancel, static_cast<uint64_t>(aRest->id)};
    if (aPending)
        return RestInput{RestAction::Withdraw, aPending};
    return {};
}

RestPlayback PlayRest(const RestState& aReport, uint32_t aRemaining, bool aGuest, bool aStarted,
                      std::optional<bool> aBegan)
{
    const bool progress = FollowRest(aReport, aRemaining);
    const bool begin = !aStarted && (aReport.phase == RestPhase::Running || progress);
    const bool running = aBegan.value_or(aStarted);
    return {begin && !aBegan, begin && aBegan && !aGuest && !running, aGuest && running && progress};
}

RestReportStep RestReport(const RestState& aReport, uint64_t aPending, PlayerId aLocal)
{
    if (aReport.phase != RestPhase::Refused)
        return RestReportStep::Apply;
    return aReport.choice == aPending && aReport.starter == aLocal ? RestReportStep::Refused : RestReportStep::Ignore;
}

bool CloseRefusal(std::optional<uint64_t> aRefused, uint64_t aPending)
{
    return aPending && aRefused == aPending;
}
} // namespace Coop

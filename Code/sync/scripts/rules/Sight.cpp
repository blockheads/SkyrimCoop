#include <scripts/rules/Sight.h>

namespace Coop
{
namespace
{
// Frame times and intervals are in milliseconds. A viewer gets a full reply window after a renewal.
constexpr uint64_t kSample = 100;
constexpr uint64_t kReply = 1000;
constexpr uint64_t kRenewal = 3000;
constexpr uint64_t kWatch = kRenewal + kReply;
} // namespace

bool CanCheckSight(const SightCheck& aCheck, ActorLife aLocal)
{
    if (aCheck.ticket == ActionId{} || aCheck.viewer != aLocal || aLocal == ActorLife{})
        return false;
    const auto& target = aCheck.target;
    if (target.placed)
        return target.placed < 0xff000000 && target.placed != 0x14 && target.body == ActorLife{};
    return target.body.actor != SubjectId{} && target.body.life != LifeId{};
}

bool AcceptSight(PlayerId aSender, const ActorFacts& aPlayer, const SightCheck& aPending, const SightReport& aReply)
{
    return aPlayer.player && aPlayer.alive && aPlayer.owner == aSender && CanCheckSight(aPending, aPlayer.body) &&
           aPending == aReply.check && (aReply.ready || !aReply.sees);
}

bool SightTimedOut(uint64_t aNow, uint64_t aSince)
{
    return aNow < aSince || aNow - aSince >= kReply;
}

bool SightIdle(uint64_t aNow, uint64_t aUsed)
{
    return aNow < aUsed || aNow - aUsed >= kWatch;
}

bool RenewSight(uint64_t aNow, uint64_t aSent, uint64_t aUsed)
{
    return aNow >= aSent && aNow - aSent >= kRenewal && !SightTimedOut(aNow, aUsed);
}

bool SightWatch::Sample(uint64_t aNow) const
{
    return !sampled || (aNow >= *sampled && aNow - *sampled >= kSample);
}

std::optional<SightReport> SightWatch::Changed(uint64_t aNow, std::optional<bool> aReading)
{
    if (!sampled)
        renewed = aNow;
    sampled = aNow;
    if (!aReading || last == aReading)
        return {};
    last = aReading;
    return SightReport{check, true, *aReading};
}

bool AcceptWatch(const CopyView& aView, bool aActive, const SightCheck& aCheck, const SightWatch* apPrevious)
{
    return aActive && aView.here != aView.host && CanCheckSight(aCheck, aView.local) &&
           (!apPrevious || aCheck.ticket >= apPrevious->check.ticket);
}

bool RetainWatch(const SightWatch& aWatch, ActorLife aLocal, uint64_t aNow)
{
    return aWatch.check.viewer == aLocal && (!aWatch.sampled || !SightIdle(aNow, aWatch.renewed));
}

SightReading ReadSightTarget(const CopyView& aView, SightTarget aTarget)
{
    if (aTarget.placed || aTarget.body == aView.local)
        return {true};
    // Equipment can be pending on a visible model. The native read checks the model itself.
    const auto it = aView.actors.find(aTarget.body.actor);
    if (it == aView.actors.end() || it->second.record.actor.body != aTarget.body || !it->second.binding ||
        it->second.binding->body != aTarget.body)
        return {};
    return {true, it->second.binding};
}

std::optional<bool> LocalSight(const ScriptView& aView, SightQuestion aQuestion, bool aLocal,
                               std::optional<ScriptPost> aClosed)
{
    if (aClosed || aView.local != aView.host || !aQuestion.Current(aView))
        return aLocal;
    return {};
}

SightCamera ReadCamera(const SightCamera& aCamera, const ScriptMember& aMember, SightTarget aTarget)
{
    if (aCamera.player != aMember.player || aCamera.check.viewer != aMember.body)
        return {aMember.player, {{}, aMember.body, aTarget}};
    auto next = aCamera;
    next.used.reset(); // The next active frame dates this read.
    return next;
}

std::optional<bool> CameraAnswer(const SightCamera& aCamera, PlayerId aSender, const ActorFacts& aPlayer,
                                 const SightReport& aReply)
{
    if (aCamera.player != aSender || !AcceptSight(aSender, aPlayer, aCamera.check, aReply))
        return {};
    // Reports on one reliable ticket are ordered. A game without the target cannot see it.
    return aReply.ready && aReply.sees;
}

bool RetainCamera(const SightCamera& aCamera, const ScriptView& aView, uint64_t aNow)
{
    const auto& check = aCamera.check;
    const auto* member = aView.Member(aCamera.player);
    const SightQuestion question{check.target, check.viewer};
    return member && question.Asks(*member) && question.Current(aView) &&
           (check.ticket == ActionId{} || !SightIdle(aNow, aCamera.sent));
}

CameraUpdate PollCamera(SightCamera aCamera, uint64_t aNow, ActionId aNext)
{
    if (!aCamera.used)
        aCamera.used = aNow;
    // Renew the same watch. A slow camera can still be answering the previous
    // request on the ordered channel when the next one goes out.
    const bool issue = aCamera.check.ticket == ActionId{};
    if (issue)
        aCamera.check.ticket = aNext;
    else if (!RenewSight(aNow, aCamera.sent, *aCamera.used))
        return {aCamera};
    aCamera.sent = aNow;
    return {aCamera, true, issue};
}

SightDeadline AwaitSight(std::optional<uint64_t> aSince, uint64_t aNow)
{
    // The first active frame starts the clock. A timeout leaves the shared answer alone.
    const auto since = aSince.value_or(aNow);
    return {since, SightTimedOut(aNow, since) ? std::optional{false} : std::nullopt};
}
} // namespace Coop

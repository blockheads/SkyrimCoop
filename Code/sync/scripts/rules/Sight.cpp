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
    return !last || (aNow >= sampled && aNow - sampled >= kSample);
}

std::optional<SightReport> SightWatch::Changed(uint64_t aNow, std::optional<bool> aReading)
{
    sampled = aNow;
    if (!last)
        renewed = aNow;
    const bool sees = aReading.value_or(false);
    if (last == sees)
        return {};
    last = sees;
    return SightReport{check, aReading.has_value(), sees};
}
} // namespace Coop

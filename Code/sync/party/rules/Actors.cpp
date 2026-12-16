#include <party/rules/Actors.h>

namespace Coop
{
ActorConsequences AfterReport(PlayerId aSender, const ActorReport& aReport, const ActorRole* apRole,
                              const ActorRecord* apRecord)
{
    if (!apRole)
        return {};
    return {apRole->player && apRole->owner == aSender && apRecord && apRecord->actor == aReport,
            aReport.state.dead && apRole->body == aReport.body && !apRole->alive};
}

DeathConsequences AfterDeath(const ActorFacts& aActor, bool aCredit)
{
    return {aActor.player, aCredit, aActor.player && !aCredit ? std::optional{aActor.owner} : std::nullopt, !aCredit};
}

bool ConfirmPair(const ActorFacts& aActor, ActorLife aBody, bool aAlive)
{
    return !aAlive && aActor.body == aBody;
}

bool RetireHorseGraph(const ActorRole* apDriver, const ActorRole* apHorse)
{
    // A graph generation belongs to one writer.
    return !apDriver || !apHorse || apDriver->owner != apHorse->owner;
}

ActorFacts ContactActor(ActorFacts aTarget, const ActorRole& aWriter)
{
    // The driver steps the controller. Health still belongs to the original owner.
    aTarget.owner = aWriter.owner;
    return aTarget;
}

bool PartyCombat(bool aAlive, bool aFighting)
{
    return aAlive && aFighting;
}

bool CanViewBodies(std::optional<bool> aAlive)
{
    return aAlive == true;
}
} // namespace Coop

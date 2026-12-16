#pragma once
#include <copy/CopyTypes.h>
#include <party/ActivityTypes.h>

namespace Coop
{
struct ActorConsequences
{
    bool pools{};
    bool stopActivities{};
};
[[nodiscard]] ActorConsequences AfterReport(PlayerId aSender, const ActorReport& aReport, const ActorRole* apRole,
                                            const ActorRecord* apRecord);
struct DeathConsequences
{
    bool player{};
    bool credited{};
    std::optional<PlayerId> fall;
    bool stopPair{};
};
[[nodiscard]] DeathConsequences AfterDeath(const ActorFacts& aActor, bool aCredit);
[[nodiscard]] bool ConfirmPair(const ActorFacts& aActor, ActorLife aBody, bool aAlive);
[[nodiscard]] bool RetireHorseGraph(const ActorRole* apDriver, const ActorRole* apHorse);
[[nodiscard]] ActorFacts ContactActor(ActorFacts aTarget, const ActorRole& aWriter);
[[nodiscard]] bool PartyCombat(bool aAlive, bool aFighting);
[[nodiscard]] bool CanViewBodies(std::optional<bool> aAlive);
} // namespace Coop

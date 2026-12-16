#include <algorithm>
#include <tools/rules/Developer.h>
#include <tools/rules/Spawning.h>

namespace Coop
{
SpawnPlace DecideSpawn(ActorLife aAt, ActorLife aLocal, const Representation* apRow)
{
    if (aAt == aLocal)
        return SpawnPlace::Local;
    return apRow && apRow->record.player && apRow->binding && apRow->binding->body == aAt ? SpawnPlace::Copy
                                                                                          : SpawnPlace::Nowhere;
}

bool KillMoveFacts::ReadPermission() const
{
    return !dead;
}

bool KillMoveFacts::ReadCombat() const
{
    return ReadPermission() && allowed;
}

bool HostileFacts::ReadHostility() const
{
    return !player && !copy && !dead;
}

bool HostileFacts::EndDeferredKill() const
{
    return ReadHostility() && hostile;
}

bool HostileFacts::Finish(bool aDeleted, bool aDead)
{
    // Releasing deferred death can itself kill or remove the actor.
    return !aDeleted && !aDead;
}
} // namespace Coop

namespace Coop::Dev
{
bool CanKillMove(const KillMoveFacts& aFacts)
{
    return aFacts.ReadCombat() && (!aFacts.inCombat || aFacts.engaging);
}

std::optional<bool> BeforeAttackRoll(bool aOriginal, std::optional<uint8_t> aChance,
                                     const std::optional<KillMoveFacts>& aFacts)
{
    if (!aChance)
        return aOriginal;
    if (!aFacts || !CanKillMove(*aFacts))
        return ShouldAttackKill(aOriginal, false, aChance, 0);
    return {};
}

bool RollExpired(const KillRoll& aRoll, uint64_t aNowMs)
{
    constexpr uint64_t kHoldMs = 1000;
    return aNowMs - aRoll.atMs >= kHoldMs;
}

std::optional<uint32_t> RememberedRoll(std::span<const KillRoll> aRolls, uint64_t aAttacker, uint64_t aTarget)
{
    const auto it = std::ranges::find_if(
        aRolls, [&](const KillRoll& aRow) { return aRow.attacker == aAttacker && aRow.target == aTarget; });
    return it == aRolls.end() ? std::nullopt : std::optional{it->roll};
}

bool DropsOldestRoll(size_t aRolls)
{
    constexpr size_t kMaxRolls = 64;
    return aRolls >= kMaxRolls;
}
} // namespace Coop::Dev

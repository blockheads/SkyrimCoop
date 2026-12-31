#include <algorithm>
#include <cmath>
#include <combat/rules/Target.h>
#include <core/rules/Number.h>

namespace Coop
{
namespace
{
constexpr uint64_t kRecentHit = 3000;
constexpr uint64_t kDamageMemory = 30000;

float Recent(const Harm& aHarm, uint64_t aNow)
{
    const auto age = aNow - aHarm.tick;
    return age >= kDamageMemory ? 0.f : aHarm.amount * std::exp2(-static_cast<float>(age) / 5000.f);
}

bool Hidden(const Candidate& aPlayer)
{
    return aPlayer.invisible || (aPlayer.sneaking && aPlayer.detection <= 0);
}
} // namespace

bool PursuesPlayers(const Enemy& aEnemy, bool aFighting, bool aTargetsPlayer, bool aEmpty, uint64_t aNow)
{
    // HostCombat removes a dead target before detection offers its replacement.
    // A fight against only NPCs must not acquire a party target this way.
    return aNow < aEnemy.angerUntil || (aFighting && (aTargetsPlayer || (aEmpty && aEnemy.hostile)));
}

bool KeepInjury(uint64_t aTick, uint64_t aNow, bool aFighting)
{
    return aNow - aTick < (aFighting ? kDamageMemory : kRecentHit);
}

void Hurt(Enemy& aEnemy, ActorLife aPlayer, float aDamage, uint64_t aNow)
{
    if (!std::isfinite(aDamage) || aDamage <= 0)
        return;
    for (auto& injury : aEnemy.injuries)
        if (injury.player == aPlayer)
        {
            injury = {aPlayer, Recent(injury, aNow) + aDamage, aNow};
            return;
        }
    aEnemy.injuries.push_back({aPlayer, aDamage, aNow});
}

ActorLife ChooseTarget(const Enemy& aEnemy, ActorLife aCurrent, ActorLife aSkyrim, std::span<const Candidate> aPlayers,
                       uint64_t aNow)
{
    const Candidate* best = nullptr;
    const Candidate* pick = nullptr;
    bool listed{};
    float most{};
    float current{};
    for (const auto& player : aPlayers)
    {
        listed |= player.player == aSkyrim;
        if (Hidden(player) || !Nonnegative(player.distance))
            continue;
        pick = player.player == aSkyrim ? &player : pick;
        const auto hit = std::ranges::find(aEnemy.injuries, player.player, &Harm::player);
        const auto damage = hit == aEnemy.injuries.end() ? 0.f : Recent(*hit, aNow);
        const bool held = player.player == aCurrent;
        const bool detected =
            !player.lost && ((player.detection > 0 && (player.stealth <= 0 || player.known)) || (held && player.known));
        if (!detected && !(player.visible && !player.sneaking && (held || damage > 0)))
            continue;
        if (held)
            current = damage;
        if (!best || damage > most ||
            (damage == most && (player.distance < best->distance || (player.distance == best->distance && held))))
        {
            best = &player;
            most = damage;
        }
    }
    if (current > 0 && most <= current * 1.25f)
        return aCurrent;
    if (!best)
        best = pick; // Nobody qualifies: Skyrim's own pick stands (47195 falls back to the last one seen).
    // That can be a player who just died, until the group drops them (44803). No target would end the fight (33234).
    return best ? best->player : listed ? ActorLife{} : aSkyrim;
}
} // namespace Coop

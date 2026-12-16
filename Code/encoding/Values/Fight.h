#pragma once
#include <Values/Identity.h>
#include <Wire/Archive.h>
#include <optional>
#include <vector>

namespace Coop
{
// The physical TESHitEvent from ProcessHit. Its projectile field is always zero.
struct WeaponContact
{
    uint32_t weapon{};
    uint8_t flags{};
    template <class T> void Fields(T& a) noexcept
    {
        a(weapon, flags);
    }
    bool operator==(const WeaponContact&) const = default;
};

// Damage is already adjusted for block, armour and the attacking game's difficulty.
struct Strike
{
    ActorLife attacker;
    ActorLife victim;
    float damage{};
    float stagger{};
    uint64_t sequence{};
    std::optional<WeaponContact> contact;
    template <class T> void Fields(T& a) noexcept
    {
        a(attacker, victim, damage, stagger, sequence, contact);
    }
    bool operator==(const Strike&) const = default;
};

struct KillCredit
{
    ActorLife killer;
    ActorLife victim;
    template <class T> void Fields(T& a) noexcept
    {
        a(killer, victim);
    }
    bool operator==(const KillCredit&) const = default;
};

struct Fight
{
    ActorLife body;
    uint8_t state{};
    std::optional<uint32_t> group;
    ActorLife target;
    std::vector<ActorLife> enemies;
    template <class T> void Fields(T& a) noexcept
    {
        a(body, state, group, target, Wire::List(enemies, 128));
    }
    bool operator==(const Fight&) const = default;
};
} // namespace Coop

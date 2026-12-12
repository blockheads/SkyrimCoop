#pragma once
#include <Values/Identity.h>
#include <Wire/Archive.h>
#include <optional>
#include <vector>

namespace Coop
{
// Damage is already adjusted for block, armour and the attacking game's difficulty.
struct Strike
{
    ActorLife attacker;
    ActorLife victim;
    float damage{};
    float stagger{};
    uint64_t sequence{};
    template <class T> void Fields(T& a) noexcept
    {
        a(attacker, victim, damage, stagger, sequence);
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

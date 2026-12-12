#pragma once
#include <Values/Identity.h>
#include <Wire/Archive.h>
#include <vector>

namespace Coop
{
// Native callbacks on the guest. Only the host supplies a pickup's actual stack and owner.
struct Offence
{
    ActorLife player;
    uint64_t sequence{};
    ActorLife victim;           // caught pickpocket
    uint32_t lock{}, opening{}; // broken pick or unlock
    SubjectId pickup{};         // 37422 inside the granted 40533
    template <class T> void Fields(T& a) noexcept
    {
        a(player, sequence, victim, lock, opening, pickup);
    }
    bool operator==(const Offence&) const = default;
};
struct HoldCrime
{
    uint32_t faction{}, violent{}, nonViolent{}, nonViolentInfamy{}, violentInfamy{};
    bool enemy{};
    template <class T> void Fields(T& a) noexcept
    {
        a(faction, violent, nonViolent, nonViolentInfamy, violentInfamy, enemy);
    }
    bool operator==(const HoldCrime&) const = default;
};
struct PartyCrime
{
    std::vector<HoldCrime> holds;
    uint32_t warnings{};
    template <class T> void Fields(T& a) noexcept
    {
        a(Wire::List(holds, 65536), warnings);
    }
    bool operator==(const PartyCrime&) const = default;
};
struct BountyLine
{
    uint32_t faction{}, gold{};
    template <class T> void Fields(T& a) noexcept
    {
        a(faction, gold);
    }
    bool operator==(const BountyLine&) const = default;
};
struct LockCaught
{
    uint32_t opening{};
    template <class T> void Fields(T& a) noexcept
    {
        a(opening);
    }
    bool operator==(const LockCaught&) const = default;
};
struct ServedTime
{
    int32_t bounty{};
    template <class T> void Fields(T& a) noexcept
    {
        a(bounty);
    }
    bool operator==(const ServedTime&) const = default;
};
} // namespace Coop

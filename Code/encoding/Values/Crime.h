#pragma once

#include <Values/GameId.h>
#include <Values/Inventory.h>
#include <Wire/Archive.h>

#include <algorithm>
#include <cstdint>
#include <vector>

struct CrimeItemOwner
{
    bool operator==(const CrimeItemOwner&) const noexcept = default;
    GameId Owner;
    uint32_t Count{};
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        // Its whole wire value: one past 32 bits stays too large (CrimeRules::ValidRequest), never its low bits.
        uint64_t quantity = Count;
        aArchive(Owner, quantity);
        Count = static_cast<uint32_t>(std::min<uint64_t>(quantity, UINT32_MAX));
    }
};

struct CrimeItem
{
    static constexpr size_t kMaxOwners = 4096;
    bool operator==(const CrimeItem&) const noexcept = default;
    Inventory::Entry Item;
    std::vector<CrimeItemOwner> Owners;
    bool Taking{};
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Item, Taking, Wire::List(Owners, kMaxOwners)); }
};

// Actions, never a guest-computed fine. The host resolves the actor and judges the action.
enum class CrimeAction : uint8_t
{
    Theft,
    Pickpocket,
    Lockpick,
    ContainerTheft,
    PayFine
};

struct CrimeGold
{
    GameId Faction;
    uint32_t Violent{};
    uint32_t NonViolent{};
    uint32_t NonViolentInfamy{};
    uint32_t ViolentInfamy{};
    bool PlayerEnemy{}; // the faction's native crime hostility flag, including zero-bounty hostility
    bool operator==(const CrimeGold&) const = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Faction, Violent, NonViolent, NonViolentInfamy, ViolentInfamy, PlayerEnemy); }
};

// A bounty the host's engine reported (37679): each guest shows the same HUD line.
struct CrimeReport
{
    GameId Faction;
    uint32_t Bounty{};
    bool operator==(const CrimeReport&) const = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Faction, Bounty); }
};

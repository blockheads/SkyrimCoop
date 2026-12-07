#pragma once

#include <Wire/Message.h>
#include <Structs/GameId.h>
#include <Structs/Inventory.h>
#include <algorithm>
#include <cstdint>

struct CrimeItemOwner
{
    bool operator==(const CrimeItemOwner&) const noexcept = default;
    GameId Owner{};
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

namespace Payloads
{
// The host checks it before judging it (CrimeRules::ValidRequest).
struct Crime
{
    static constexpr size_t kMaxEntries = 4096; // item lines and ownership stacks combined

    uint32_t Sequence{};
    CrimeAction Action{};
    GameId Target{};
    uint32_t TargetActor{}; // session id instead of Target for a copied actor
    GameId Item{};
    GameId Owner{}; // theft: the item's owner StealAlarm was given (a created item's target is its owner actor)
    uint32_t Count{}; // theft quantity; lockpick menu attempt id
    bool GoToJail{}; // native PayFine: move to the release marker, not a jail sentence
    bool RemoveStolenItems{};
    bool AllowWarning{};
    std::vector<CrimeItem> Items; // container close: native item actions, never the menu's money total

    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        // Lines and their owners share kMaxEntries: each owner list may take what the ones before left.
        size_t owners = 0;
        const auto cLine = [&](auto& aLineArchive, CrimeItem& aLine) {
            const size_t cTaken = std::min(kMaxEntries, Items.size() + owners);
            aLineArchive(aLine.Item, aLine.Taking, Wire::List(aLine.Owners, TArchive::kReading ? kMaxEntries - cTaken : kMaxEntries));
            owners += aLine.Owners.size();
        };
        aArchive(Sequence, Wire::Bits<8>(Action), Target, TargetActor, Item, Owner, Count, GoToJail, RemoveStolenItems, AllowWarning,
                 Wire::List(Items, kMaxEntries, cLine));
    }
    bool operator==(const Crime&) const noexcept = default;
};
} // namespace Payloads
struct CrimeRequest final : MessageOf<Payloads::Crime, kCrimeRequest> {};

struct CrimeGold
{
    GameId Faction{};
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
    GameId Faction{};
    uint32_t Bounty{};
    bool operator==(const CrimeReport&) const = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Faction, Bounty); }
};

namespace Payloads
{
// Absolute totals: retransmission cannot add bounty. A full snapshot also clears absent factions.
struct CrimeState
{
    // Crime state rows: one per crime faction, far fewer than this.
    static constexpr uint64_t kMaxRows = 4096;
    std::vector<CrimeGold> Gold;
    std::vector<CrimeReport> Reports; // shown once, never a total
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Wire::List(Gold, kMaxRows), Wire::List(Reports, kMaxRows));
    }
    bool operator==(const CrimeState&) const noexcept = default;
};
} // namespace Payloads
struct NotifyCrimeState final : MessageOf<Payloads::CrimeState, kNotifyCrimeState> {};

namespace Payloads
{
struct LockCrime
{
    uint32_t Attempt{};
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Attempt); }
    bool operator==(const LockCrime&) const noexcept = default;
};
} // namespace Payloads
struct NotifyLockCrime final : MessageOf<Payloads::LockCrime, kNotifyLockCrime> {};

// A fine's (Faction: every stolen item into its chest) or a steal warning's given-back (Owner: what it owns, to To or
// ToActor), run on the player's own game: only it keeps its items' ownership (crime.md).
struct CrimeConfiscation
{
    uint32_t Actor{}; // engine bridge: form id; HostGame: session id
    GameId Faction{};
    GameId Owner{};
    GameId To{};
    uint32_t ToActor{}; // as Actor
    bool operator==(const CrimeConfiscation&) const noexcept = default;
};

namespace Payloads
{
struct NotifyCrimeConfiscation
{
    uint32_t Id{};
    GameId Faction{};
    GameId Owner{};
    GameId To{};
    uint32_t ToActor{}; // session id
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Id, Faction, Owner, To, ToActor); }
    bool operator==(const NotifyCrimeConfiscation&) const noexcept = default;
};
} // namespace Payloads
struct NotifyCrimeConfiscation final : MessageOf<Payloads::NotifyCrimeConfiscation, kNotifyCrimeConfiscation> {};

namespace Payloads
{
// What the host's NPCs see of a guest's player, to that guest only on change (stealth.md "The eye is the host's"):
// its copy's highest detection level and seeing count (41408), lowest stealth points (46877).
struct StealthEye
{
    static constexpr int32_t kUnseen = -1000; // 41408 with nobody judging it, the floor sent

    int32_t Level{kUnseen};
    uint32_t Seeing{};
    float Stealth{100.f};

    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        // Level above kUnseen: a short varint.
        uint32_t above = TArchive::kReading ? 0 : static_cast<uint32_t>(std::max(Level, kUnseen) - kUnseen);
        aArchive(above, Seeing, Stealth);
        if constexpr (TArchive::kReading)
            Level = static_cast<int32_t>(above & 0x7FFFFFFF) + kUnseen;
    }
    bool operator==(const StealthEye&) const noexcept = default;
};
} // namespace Payloads
struct NotifyStealthEye final : MessageOf<Payloads::StealthEye, kNotifyStealthEye> {};

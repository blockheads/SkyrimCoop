#pragma once

#include <Messages/CrimeMessages.h>
#include <core/ActorProof.h>

#include <cstdint>
#include <span>

// A fine's (Faction: every stolen item into its chest) or a steal warning's given-back (Owner: what it owns, to To or
// ToActor), run on the player's own game: only it keeps its items' ownership (crime.md).
struct CrimeConfiscation
{
    uint32_t Actor{}; // engine bridge: form id; HostGame: session id
    GameId Faction;
    GameId Owner;
    GameId To;
    uint32_t ToActor{}; // as Actor
    bool operator==(const CrimeConfiscation&) const noexcept = default;
};

class ICrimeBridge
{
  public:
    enum class Role : uint8_t
    {
        Offline,
        Host,
        Guest
    };
    virtual ~ICrimeBridge() = default;
    virtual void SetRole(Role) noexcept = 0;
    virtual std::vector<CrimeRequest> TakeActions() noexcept = 0;
    [[nodiscard]] virtual std::vector<CrimeGold> ReadGold() const noexcept = 0;
    virtual void ApplyGold(const std::vector<CrimeGold>&) noexcept = 0;
    // True when the native lockpick check caught this attempt.
    virtual bool Judge(const CopyActor& acActor, const CrimeRequest&) noexcept = 0;
    // Asks every witness for its detection of this copy; a later detection pass answers (crime.md).
    virtual void AskWitnesses(const CopyActor& acActor) noexcept = 0;
    // The NPC is hostile for a party crime (CrimeRules::Grudge, crime.md).
    [[nodiscard]] virtual bool PartyIsCriminalTo(uint32_t aActorFormId) const noexcept = 0;
    virtual void LockCaught(uint32_t aAttempt) noexcept = 0;
    virtual std::vector<CrimeConfiscation> TakeConfiscations() noexcept = 0;
    // A paid fine's stolen items from this game's player into the faction's chest (CrimeConfiscation.Faction).
    virtual void Confiscate(const CrimeConfiscation&) noexcept = 0;
    virtual void UpdatePlayers(std::span<const uint32_t> aActorFormIds) noexcept = 0;
    // The bounties the host's engine reported for the party since the last call (37679).
    virtual std::vector<CrimeReport> TakeReports() noexcept = 0;
    // The engine's bounty HUD line for a report from the host.
    virtual void ShowReport(const CrimeReport&) noexcept = 0;
    // The host's NPCs whose fight with the party a paid fine ended since the last call (FinePaidEvent).
    virtual std::vector<uint32_t> TakeFinedFighters() noexcept = 0;
};

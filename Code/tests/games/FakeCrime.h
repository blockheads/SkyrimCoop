#pragma once

#include "FakeEngine.h"
#include <crime/ICrimeBridge.h>
#include <core/FormIds.h>
#include <core/SessionIds.h>
#include <crime/CrimeRules.h>
#include <functional>
#include <map>
#include <set>

// Engine seam only. Native witnesses/costs are covered by the Skyrim scenarios.
struct FakeCrime final : ICrimeBridge
{
    Role CurrentRole{};
    std::vector<CrimeGold> Gold;
    std::vector<CrimeRequest> Actions;
    std::vector<std::pair<uint32_t, CrimeRequest>> Judged;
    std::function<bool(uint32_t, const CrimeRequest&)> JudgeAction;
    uint32_t Caught{};
    std::vector<CrimeConfiscation> Confiscations;
    std::vector<CrimeConfiscation> Confiscated;
    std::vector<uint32_t> CrimePlayers;
    void UpdatePlayers(std::span<const uint32_t> aPlayers) noexcept override
    {
        CrimePlayers.assign(aPlayers.begin(), aPlayers.end());
        ProcessPendingCrimes(); // the host's frame: each witness's UpdateHighProcessAI
    }
    // Skyrim: StealAlarm puts every loaded NPC on the crime's witness list and gives it the crime, seen or not
    // (Crime__AddWitness 42506, SetPendingCrime 39557). On its next update (39631) each looks at the crime's
    // criminal, the engine's player: seen, an alarm at that player; unseen, off the witness list (crime.md,
    // "A hidden guest's theft judged by who sees the host").
    std::map<uint32_t, uint32_t> PendingCrimes; // by witness, the crime it holds
    CrimeRules::PendingCriminals Criminals;     // the bridge's 39557 hook in Judge's scope
    std::vector<uint32_t> Alarms;               // witnesses that saw the criminal and raised the alarm
    uint32_t CrimeIds{};
    void GiveWitnessesTheCrime(uint32_t aCriminal) noexcept
    {
        ++CrimeIds;
        for (const auto& [cId, cActor] : m_engine.Actors)
            if (cId != aCriminal && cId != FakeEngine::kPlayer && cActor.Loaded && !cActor.Dead && !cActor.Player)
            {
                PendingCrimes[cId] = CrimeIds;
                Criminals.Set(cId, CrimeIds, aCriminal);
                Grudges[cId].Witness = true;
            }
    }
    void ProcessPendingCrimes() noexcept
    {
        for (const auto& [cWitness, cCrime] : std::exchange(PendingCrimes, {}))
        {
            // The bridge's 39631 and 37757 hooks: the copy its crime named, in Judge's scope again.
            const uint32_t cCopy = Criminals.Of(cWitness, cCrime);
            if (cCopy && !m_engine.Actors.contains(cCopy))
            {
                Criminals.Judged(cWitness, 0); // the thief left: removed as a witness, crime dropped
                Grudges[cWitness].Witness = false;
                continue;
            }
            const uint32_t cBody = cCopy ? cCopy : FakeEngine::kPlayer;
            const auto cSees = m_engine.SeesOf.find(cBody);
            const auto* cpLevel = [&] -> const int32_t* {
                if (cSees == m_engine.SeesOf.end())
                    return nullptr;
                const auto cFound = cSees->second.find(cWitness);
                return cFound == cSees->second.end() ? nullptr : &cFound->second;
            }();
            if (!cpLevel)
            {
                PendingCrimes[cWitness] = cCrime; // no state of the criminal yet (37757): kept for a later update
                continue;
            }
            Criminals.Judged(cWitness, 0);
            if (*cpLevel > 0)
                Alarms.push_back(cWitness);
            else
                Grudges[cWitness].Witness = false;
        }
    }

    std::vector<CrimeConfiscation> TakeConfiscations() noexcept override
    {
        return std::exchange(Confiscations, {});
    }
    void Confiscate(const CrimeConfiscation& acDue) noexcept override
    {
        Confiscated.push_back(acDue);
    }

    void SetRole(Role aRole) noexcept override
    {
        CurrentRole = aRole;
    }
    std::vector<CrimeRequest> TakeActions() noexcept override
    {
        return std::exchange(Actions, {});
    }
    [[nodiscard]] std::vector<CrimeGold> ReadGold() const noexcept override
    {
        return Gold;
    }
    void ApplyGold(const std::vector<CrimeGold>& aGold) noexcept override
    {
        Gold = aGold;
    }
    explicit FakeCrime(FakeEngine& aEngine) noexcept : m_engine(aEngine)
    {
    }
    // Thefts past CrimeBridge::Judge's checks (CrimeRules), with the owner StealAlarm gets. Skyrim: IsAnOwner (20210)
    // reads an actor reference as the player's, so an ownership check of an actor stops there.
    struct Alarm
    {
        CrimeRequest Request;
        GameId Owner;
    };
    std::vector<Alarm> Stolen;
    std::vector<uint32_t> Pickpocketed; // PickpocketAlarm's victims (37423), past Judge's checks
    // Opt-in StealAlarm (37422) for a seen theft: the owner's warning (37556, to the thief: a guest's copy in the
    // engine's player's place) while the party has warnings left and the judge allows one, else bounty.
    bool SeenThefts = false;
    uint32_t TheftWarnings{};
    struct Warning
    {
        uint32_t Thief; // form id: the guest's copy
        GameId Owner;
    };
    std::vector<Warning> Warnings;
    // Skyrim: the warning's step (procedure 40) reaches the thief and takes back what the owner owns (Confiscate 16120)
    // into the owner; from a copy, which keeps no ownership, it goes to the guest's game.
    void EndWarnings(uint32_t aOwnerActor) noexcept
    {
        for (const auto& warning : std::exchange(Warnings, {}))
            Confiscations.push_back({.Actor = warning.Thief, .Owner = warning.Owner, .ToActor = aOwnerActor});
    }
    bool Judge(const CopyActor& acActor, const CrimeRequest& aRequest) noexcept override
    {
        const uint32_t cActor = acActor.FormId();
        Judged.emplace_back(cActor, aRequest);
        if (aRequest.Action == CrimeAction::PayFine)
            PayFine(aRequest.Target);
        const auto cTarget = aRequest.TargetActor ? m_engine.Actors.find(Utils::GetFormIdBySessionId(aRequest.TargetActor)) : m_engine.Actors.end();
        const auto cCriminal = m_engine.Actors.find(cActor);
        const bool cActorTarget = cTarget != m_engine.Actors.end();
        const auto cChecks = CrimeRules::ChecksFor(aRequest.Action, cActorTarget);
        const bool cElsewhere = cActorTarget && cCriminal != m_engine.Actors.end() && cTarget->second.Cell != cCriminal->second.Cell;
        const bool cStops = (cActorTarget && cChecks.Ownership) || (cChecks.SameCell && cElsewhere);
        if (aRequest.Action == CrimeAction::Theft && !cStops)
        {
            const GameId cTargetOwner = cActorTarget ? ToSession(cTarget->second.Owner).value_or(GameId{}) : GameId{};
            Stolen.push_back({aRequest, CrimeRules::AlarmOwner(aRequest.Owner, cTargetOwner)});
        }
        if (aRequest.Action == CrimeAction::Pickpocket && cActorTarget && !cStops)
            Pickpocketed.push_back(cTarget->first);
        const bool cTheft = (aRequest.Action == CrimeAction::Theft && !cStops) || aRequest.Action == CrimeAction::ContainerTheft;
        // A warned theft returns before the witness loop (37556, then 37422 returns).
        const bool cWarned = SeenThefts && cTheft && aRequest.AllowWarning && TheftWarnings < 2;
        if (cTheft && !cWarned)
            GiveWitnessesTheCrime(cActor);
        if (SeenThefts && cTheft)
        {
            if (cWarned)
            {
                ++TheftWarnings;
                // Skyrim: 37556 names g_thePlayer; the bridge's swaps put the criminal's copy there (CrimeRules::Warned).
                const uint32_t cWarned = CrimeRules::Warned<uint32_t>(FakeEngine::kPlayer, FakeEngine::kPlayer, cActor);
                Warnings.push_back({cWarned, Stolen.empty() ? aRequest.Owner : Stolen.back().Owner});
            }
            else if (Gold.empty())
                Gold.push_back({GameId(0, 0x28170), 0, 5});
            else
                Gold.front().NonViolent += 5;
        }
        return JudgeAction && JudgeAction(cActor, aRequest);
    }
    // Skyrim: a witness's state of a copy goes stale, and an ask is answered by a later detection pass (crime.md).
    uint32_t Asks{};
    void AskWitnesses(const CopyActor&) noexcept override
    {
        ++Asks;
    }
    // What each NPC holds against the party, as Skyrim keeps it (crime.md, "Who an NPC fights for a party crime").
    std::map<uint32_t, CrimeRules::Grudge> Grudges;
    [[nodiscard]] bool PartyIsCriminalTo(uint32_t aActorFormId) const noexcept override
    {
        const auto cGrudge = Grudges.find(aActorFormId);
        return cGrudge != Grudges.end() && CrimeRules::PartyIsCriminalTo(cGrudge->second);
    }
    std::vector<CrimeReport> Reports; // reported by this game's engine (37679), not yet taken
    std::vector<CrimeReport> Shown;   // bounty lines this game's HUD showed
    std::vector<CrimeReport> TakeReports() noexcept override
    {
        return std::exchange(Reports, {});
    }
    void ShowReport(const CrimeReport& acReport) noexcept override
    {
        Shown.push_back(acReport);
    }
    // Skyrim: PayFine (40659) drops each party body as a target of every combat group (41340 -> 46875); the bridge
    // lists the paid hold's NPCs that were fighting one.
    std::map<uint32_t, GameId> CrimeFactionOf; // NPC -> its crime faction
    std::vector<uint32_t> FinedFighters;
    void PayFine(const GameId& acFaction) noexcept
    {
        for (const auto& [cId, actor] : m_engine.Actors)
        {
            const uint32_t cTarget = actor.Ai.CombatTargetId;
            if (actor.Player || actor.Copy || !cTarget || !m_engine.Actors.contains(cTarget) ||
                !(cTarget == FakeEngine::kPlayer || m_engine.Actors.at(cTarget).Player))
                continue;
            m_engine.GroupTargetsDropped.insert(cId);
            if (const auto cFaction = CrimeFactionOf.find(cId); cFaction != CrimeFactionOf.end() && cFaction->second == acFaction)
                FinedFighters.push_back(cId);
        }
    }
    std::vector<uint32_t> TakeFinedFighters() noexcept override
    {
        return std::exchange(FinedFighters, {});
    }
    void LockCaught(uint32_t aAttempt) noexcept override
    {
        Caught = aAttempt;
    }

private:
    FakeEngine& m_engine;
};

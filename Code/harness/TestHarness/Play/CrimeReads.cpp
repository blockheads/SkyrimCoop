#include <AI/AIProcess.h>
#include <AI/AITimer.h>
#include <Combat/CombatManager.h>
#include <Crime.h>
#include <Diagnostics/ActorIndex.h>
#include <Forms/ActorValueInfo.h>
#include <Forms/TESFaction.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESPackage.h>
#include <Functions/AI.h>
#include <Functions/Actor.h>
#include <Functions/References.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <TES.h>
#include <TestHarness/Play/CrimeReads.h>
#include <TestHarness/Play/LocalPlay.h>
#include <adapters/Actors/Reference.h>
#include <algorithm>
#include <limits>
#include <map>

namespace TestHarness::CrimeReads
{
namespace
{
using Json = nlohmann::json;

uint32_t Id(const TESForm* apForm)
{
    return apForm ? apForm->formID : 0;
}

bool Enemy(const TESFaction* apFaction)
{
    // Read kPlayerIsEnemy directly. Calling 24504 can expire it.
    return apFaction && (reinterpret_cast<const CrimeEngine::Faction*>(apFaction)->Flags & 8u) != 0;
}

bool PlayerCopy(const Actor& aActor)
{
    if (!aActor.IsTemporary())
        return false;
    const auto index = Diagnostics::IndexActors(Coop::LocalPlay::ActorStatus().get());
    const auto it = index.find(aActor.formID);
    return it != index.end() && it->second.copy && it->second.player;
}

bool Witnessed(Actor& aActor, PlayerCharacter& aPlayer)
{
    auto* lists = ProcessLists::Get();
    for (uint32_t type = 0; lists && type < CrimeEngine::cCrimeTypes; ++type)
        if (lists->HasKnownCrime(nullptr, &aPlayer, &aActor, type, 0, -1))
            return true;
    return false;
}

bool OffMeter(const Actor& aActor)
{
    return (aActor.flags2 & Actor::kDoNotShowOnStealthMeter) != 0;
}

// 41408 only applies these exclusions to PlayerRef. For a copy, ask the same witnesses with 37758.
bool MeterWitness(const Actor& aActor, Actor& aTarget)
{
    return aActor.currentProcess && !aActor.IsDead() &&
           (aActor.flags1 & (Actor::kProcessMe | Actor::kSkipDetectionMeter | Actor::kPlayerTeammate)) ==
               Actor::kProcessMe &&
           !OffMeter(aActor) && aActor.GetCommandingActor() != &aTarget;
}
} // namespace

Json Bounty(const PlayerCharacter& aPlayer)
{
    const auto& state = reinterpret_cast<const CrimeEngine::Player&>(aPlayer);
    const auto& gold = state.Bounty;
    const auto* data = reinterpret_cast<const CrimeEngine::DataHandler*>(ModManager::Get());
    if (!data || (data->Factions.length && !data->Factions.data))
        return {{"ok", false}, {"error", "crime factions unavailable"}};

    struct Hold
    {
        uint32_t violent{}, nonviolent{};
        bool enemy{};
    };
    std::map<uint32_t, Hold> holds;
    // 40653 leaves zero rows behind. A scripted enemy may have no gold row at all.
    for (uint32_t i = 0; gold.Entries && i < gold.Capacity; ++i)
    {
        const auto& row = gold.Entries[i];
        if (!row.Next || !row.Faction || row.Faction->IsTemporary())
            continue;
        const auto& value = row.Value;
        if (value.Violent || value.NonViolent || value.ViolentInfamy || value.NonViolentInfamy)
            holds[row.Faction->formID] = {value.Violent, value.NonViolent, Enemy(row.Faction)};
    }
    for (uint32_t i = 0; i < data->Factions.length; ++i)
        if (const auto* faction = data->Factions[i]; Enemy(faction) && !faction->IsTemporary())
            holds[faction->formID].enemy = true;
    auto rows = Json::array();
    for (const auto& [id, hold] : holds)
        rows.push_back(
            {{"faction", id}, {"violent", hold.violent}, {"nonviolent", hold.nonviolent}, {"enemy", hold.enemy}});
    return {{"ok", true},
            {"bounty", std::move(rows)},
            {"reporting", (state.Flags4 & 4u) != 0},
            {"warnings", state.TheftWarnings}};
}

Json State(Actor& aActor, TESFaction& aFaction, PlayerCharacter& aPlayer)
{
    // Ask the actor itself. A copy must reach 37379 just like an ordinary NPC.
    ENGINE_FUNCTION(playerGold, 40641);
    ENGINE_FUNCTION(actorGold, 37379);
    const auto gold = &aActor == &aPlayer ? playerGold(&aActor, &aFaction) : actorGold(&aActor, &aFaction);
    const auto* faction = aActor.GetCrimeFaction();
    const bool enemy = Enemy(faction);
    const bool angry = aActor.IsAngryWithPlayer();
    ENGINE_FUNCTION(crimes, 11726);
    const auto* list = crimes(&aActor.extraData);
    const bool victim = list && (list->entry.data || list->entry.next);
    const bool npc = &aActor != &aPlayer && !PlayerCopy(aActor);
    const bool witnessed = npc && Witnessed(aActor, aPlayer);
    const auto* process = aActor.currentProcess;
    const auto* package = process ? process->currentPackage.package : nullptr;
    return {{"ok", true},
            {"bounty", gold},
            {"crime_faction", Id(faction)},
            {"faction_enemy", enemy},
            {"attack_on_sight", (aActor.flags2 & SkyrimRuntime::AttackOnSight) != 0},
            {"angry", angry},
            {"pending_crime", process && process->highProcess && process->highProcess->pendingCrime},
            {"package_type", package ? package->packType : 0xFF},
            {"stole_today", (aPlayer.flags1 & 0x8000u) != 0}, // StealAlarm (37422)
            {"theft_warnings", reinterpret_cast<const CrimeEngine::Player&>(aPlayer).TheftWarnings},
            {"victim", victim},
            {"witnessed", witnessed},
            {"party_criminal", npc && (enemy || angry || victim || witnessed)},
            {"assistance", aActor.GetActorValue(ActorValueInfo::kAssistance)},
            {"combat_target", TESObjectREFR::FormIdByHandle(aActor.combatHandle)}};
}

Json Reaction(Actor& aActor, Actor& aTarget)
{
    ENGINE_FUNCTION(target, 38571);
    ENGINE_FUNCTION(attack, 37534);
    const auto aggression = static_cast<int32_t>(aActor.GetActorValue(ActorValueInfo::kAggression));
    return {{"ok", true},
            {"reaction", aActor.GetFactionReaction(&aTarget)},
            {"hostile", aActor.IsHostileToActor(&aTarget)},
            {"combat_target", target(&aActor, &aTarget)},
            {"targets_me", target(&aTarget, &aActor)},
            {"should_attack", attack(&aActor, &aTarget, aggression, 0xFF)},
            {"crime_faction", Id(aActor.GetCrimeFaction())},
            {"assistance", aActor.GetActorValue(ActorValueInfo::kAssistance)}};
}

Json Trespass(const Actor& aActor, PlayerCharacter& aPlayer)
{
    auto* cell = aActor.GetParentCellEx();
    if (!cell)
        return {{"ok", false}, {"error", "actor has no cell"}};
    // Read the copy's own flag and the party player's permissions in that cell (18909).
    ENGINE_FUNCTION(allowed, 18908);
    ENGINE_FUNCTION(owner, 18982);
    ENGINE_FUNCTION(friendship, 40669);
    auto* faction = Cast<TESFaction>(owner(cell));
    return {{"ok", true},
            {"flag", (aActor.flags2 & SkyrimRuntime::Trespassing) != 0},
            {"owner", Id(cell->GetOwner())},
            {"trespass", cell->IsTrespassing(&aPlayer)},
            {"reporting", (reinterpret_cast<const CrimeEngine::Player&>(aPlayer).Flags4 & 4u) != 0},
            {"cell_flags", cell->cellFlags[0] | (cell->cellFlags[1] << 8)},
            {"allowed", allowed(cell, &aPlayer)},
            {"friendship", faction ? friendship(&aPlayer, faction) : 0u}};
}

Json Knowledge(const Actor& aWitness, Actor& aTarget)
{
    // 39763 only finds existing knowledge. It must never turn a passive watch into a detection request.
    ENGINE_FUNCTION(find, 39763);
    auto* high = aWitness.currentProcess ? aWitness.currentProcess->highProcess : nullptr;
    const auto* known = high ? find(high, &aTarget) : nullptr;
    Json result{
        {"ok", true}, {"known", known != nullptr}, {"high", high != nullptr}, {"not_on_meter", OffMeter(aWitness)}};
    if (known)
    {
        result["queued"] = known->RequestedAt != -std::numeric_limits<float>::max();
        if (const auto* state = known->State)
        {
            result["level"] = state->Level;
            result["age"] = AITimer::GetAITime() - state->UpdatedAt;
            result["seen"] = state->Seen;
            result["los"] = state->LineOfSight;
        }
    }
    return result;
}

Json Meter(Actor& aTarget)
{
    auto* lists = ProcessLists::Get();
    POINTER_SKYRIMSE(CombatManager*, manager, 405246);
    ENGINE_FUNCTION(lowest, 46877);
    ENGINE_FUNCTION(fresh, 37758);
    if (!lists || !*manager.Get() || (lists->highActorHandleArray.length && !lists->highActorHandleArray.data))
        return {{"ok", false}, {"error", "stealth meter unavailable"}};
    const bool local = &aTarget == PlayerCharacter::Get();
    uint32_t seeing{};
    int32_t level = local ? lists->RequestHighestDetectionLevelAgainstActor(&aTarget, seeing) : -1000;
    const auto index = Diagnostics::IndexActors(Coop::LocalPlay::ActorStatus().get());
    auto sources = Json::array();
    const auto& handles = lists->highActorHandleArray;
    for (uint32_t i = 0; i < handles.length; ++i)
    {
        const Coop::Native::Reference ref(handles[i]);
        auto* actor = ref.Get();
        if (!actor || actor == &aTarget || actor->IsStillLoading())
            continue;
        const auto it = index.find(actor->formID);
        const bool copy = it != index.end() && it->second.copy;
        if (!local && !copy && actor != PlayerCharacter::Get() && MeterWitness(*actor, aTarget))
        {
            if (const auto* state = fresh(actor, &aTarget, 3))
            {
                level = std::max(level, state->Level);
                seeing += state->Seen;
            }
        }
        auto source = Knowledge(*actor, aTarget);
        if (!source.contains("level"))
            continue;
        source["actor"] = actor->formID;
        source["other_player"] = copy && it->second.player;
        sources.push_back(std::move(source));
    }
    return {{"ok", true},
            {"level", level},
            {"seeing", seeing},
            {"stealth", lowest(*manager.Get(), &aTarget)},
            {"in_combat", aTarget.IsInCombat()},
            {"sources", std::move(sources)}};
}
} // namespace TestHarness::CrimeReads

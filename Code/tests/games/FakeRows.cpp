// The fake engine's rows (Code/engine/Copy/'s Perks, Factions and Names over FakeEngine's maps): what a copy takes
// from its owner, read and applied on the current game's fake.
#include "FakeEngine.h"

#include <actorstate/FactionsChangeEvent.h>
#include <EngineNames.h>
#include <core/FormIds.h>
#include <core/Follows.h>
#include <core/World.h>
#include <actorstate/FactionsPart.h>
#include <Values/Perks.h>

template <> std::optional<std::variant<OwnedActor, CopyActor>> SideAt<OwnedActor, CopyActor>::At(uint32_t aFormId) noexcept
{
    const auto& cActors = World::Get().GetActorBridge();
    if (const auto cOwned = cActors.Own(aFormId))
        return *cOwned;
    if (const auto cCopy = cActors.Copy(aFormId))
        return *cCopy;
    return std::nullopt;
}

namespace
{
Perks ReadPerks(OwnedActor aOwner)
{
    const FakeEngine& cEngine = FakeEngine::Current();
    Perks perks;
    if (aOwner.FormId() != FakeEngine::kPlayer)
        return perks;
    perks.Ranks = cEngine.Player.Perks;
    if (const auto it = cEngine.AddedSpells.find(FakeEngine::kPlayer); it != cEngine.AddedSpells.end())
        for (const uint32_t cSpell : it->second)
            if (const auto cId = ToSession(cSpell))
                perks.Spells.push_back(*cId);
    return perks;
}

Applied ApplyPerks(CopyActor aCopy, const Perks& acPerks)
{
    FakeEngine& engine = FakeEngine::Current();
    engine.ActorPerks[aCopy.FormId()] = acPerks.Ranks;
    auto& spells = engine.AddedSpells[aCopy.FormId()];
    spells.clear();
    for (const GameId& cId : acPerks.Spells)
        spells.insert(ToGame(cId));
    return Applied::Done;
}

// Actor::GetFactions / SetFactions over Factions (Skyrim.esm factions: mod 0).
FactionsPart ReadFactions(OwnedActor aOwner)
{
    const FakeEngine& cEngine = FakeEngine::Current();
    FactionsPart factions;
    if (const auto it = cEngine.Factions.find(aOwner.FormId()); it != cEngine.Factions.end())
        for (const auto& [cFaction, cRank] : it->second)
        {
            Faction& faction = factions.ExtraFactions.emplace_back();
            faction.Id = GameId(0, cFaction);
            faction.Rank = static_cast<int8_t>(cRank);
        }
    return factions;
}

Applied ApplyFactions(CopyActor aCopy, const FactionsPart& acFactions)
{
    auto& factions = FakeEngine::Current().Factions[aCopy.FormId()];
    factions.clear();
    for (const auto& cFaction : acFactions.ExtraFactions)
        factions[cFaction.Id.BaseId] = cFaction.Rank; // NOLINT(bugprone-signed-char-misuse): a rank is a signed number, its sign kept
    return Applied::Done;
}

std::string ReadName(OwnedActor aOwner)
{
    return FakeEngine::Current().GetActorDisplayName(aOwner.FormId());
}

Applied ApplyName(CopyActor aCopy, const std::string& acName)
{
    FakeEngine& engine = FakeEngine::Current();
    if (!acName.empty() && !SameName(engine.GetActorDisplayName(aCopy.FormId()), acName))
        engine.SetActorDisplayName(aCopy.FormId(), acName);
    return Applied::Done;
}

const CopyRow s_perks = Follows<RecordKind::kPerks>(Players, EveryFrame, &ReadPerks, &ApplyPerks);
const CopyRow s_factions = Follows<RecordKind::kFactions>(Actors, On<FactionsChangeEvent>, &ReadFactions, &ApplyFactions);
const CopyRow s_names = Follows<RecordKind::kName>(Actors, EveryFrame, &ReadName, &ApplyName);
} // namespace

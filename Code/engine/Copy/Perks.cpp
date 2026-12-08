// A player's copy holds its owner's perks and added spells, for native conditions and scripts (HasPerk, HasSpell).
// Read every frame: RemovePerk queues its change (40682), so no call marks when the list is complete.
#include <Copy/Rows.h>

#include <Actor.h>
#include <Components/BGSPerkRankArray.h>
#include <core/FormIds.h>
#include <core/MainLoopTasks.h>
#include <Forms/BGSPerk.h>
#include <Forms/SpellItem.h>
#include <Forms/TESNPC.h>
#include <Memory.h>
#include <PlayerCharacter.h>
#include <Structs/Perks.h>

#include <algorithm>
#include <optional>
#include <tuple>

namespace
{
// A perk the player has at a rank, by its session id (none: not one this session knows).
std::optional<PlayerRecord::Perk> RankOf(const PlayerCharacter::PerkRank* apRank)
{
    const auto cId = apRank && apRank->perk ? ToSession(apRank->perk->formID) : std::nullopt;
    return cId && apRank->rank ? std::optional(PlayerRecord::Perk{*cId, apRank->rank}) : std::nullopt;
}

// The spells added to it (AddSpell), by their session ids.
std::vector<GameId> SpellsOf(Actor& aActor)
{
    std::vector<GameId> spells;
    for (uint32_t i = 0; i < aActor.addedSpells.size; ++i)
        if (const auto* cpSpell = aActor.addedSpells.Get(i); const auto cId = cpSpell ? ToSession(cpSpell->formID) : std::nullopt)
            spells.push_back(*cId);
    return spells;
}

Perks ReadPerks(OwnedRef aOwner)
{
    Perks perks;
    auto* pPlayer = Cast<PlayerCharacter>(aOwner.Get());
    if (!pPlayer)
        return perks;
    for (const PlayerCharacter::PerkRank* cpRank : pPlayer->perkRanks)
        if (const auto cRank = RankOf(cpRank))
            perks.Ranks.push_back(*cRank);
    // Each perk once, at its highest rank, in id order.
    std::ranges::sort(perks.Ranks, [](const auto& acA, const auto& acB) {
        return std::tuple(acA.Id.ModId, acA.Id.BaseId, acB.Rank) < std::tuple(acB.Id.ModId, acB.Id.BaseId, acA.Rank);
    });
    const auto cRepeated = std::ranges::unique(perks.Ranks, {}, &PlayerRecord::Perk::Id);
    perks.Ranks.erase(cRepeated.begin(), cRepeated.end());
    perks.Spells = SpellsOf(*pPlayer);
    return perks;
}

// The owner's added spells, for HasSpell: written, not AddSpell'd (38716 casts an ability, the owner's to apply).
void PutSpells(Actor& aCopy, const Perks& acPerks)
{
    std::vector<SpellItem*> spells;
    for (const GameId& cId : acPerks.Spells)
        if (auto* pSpell = Cast<SpellItem>(TESForm::GetById(ToGame(cId))))
            spells.push_back(pSpell);
    aCopy.addedSpells.Assign(spells);
}

// Its unique base's ranks replaced (TESNPC::CopyPerkRankArray, CommonLib).
void PutRanks(TESNPC& aBase, const Perks& acPerks)
{
    std::vector<PerkRankData> ranks;
    for (const auto& cRank : acPerks.Ranks)
        if (auto* pPerk = cRank.Rank ? Cast<BGSPerk>(TESForm::GetById(ToGame(cRank.Id))) : nullptr)
            ranks.push_back({pPerk, cRank.Rank});
    auto* pRanks = ranks.empty() ? nullptr : static_cast<PerkRankData*>(Memory::Allocate(ranks.size() * sizeof(PerkRankData)));
    if (pRanks)
        std::ranges::copy(ranks, pRanks);
    Memory::Free(aBase.perkRanks.perkRanks);
    aBase.perkRanks.perkRanks = pRanks;
    aBase.perkRanks.count = static_cast<uint32_t>(ranks.size());
}

// Between engine frames, on the copy still there.
void PutPerks(uint32_t aFormId, const Perks& acPerks)
{
    const auto cSide = SideOf(Cast<Actor>(TESForm::GetById(aFormId)));
    if (!cSide || !std::holds_alternative<CopyRef>(*cSide))
        return;
    Actor* pCopy = std::get<CopyRef>(*cSide).Get();
    PutSpells(*pCopy, acPerks);
    if (auto* pBase = Cast<TESNPC>(pCopy->baseForm); pBase && pBase->IsTemporary())
        PutRanks(*pBase, acPerks);
}

Applied ApplyPerks(CopyRef aCopy, const Perks& acPerks)
{
    MainLoopTasks::Queue([cFormId = aCopy->formID, acPerks] { PutPerks(cFormId, acPerks); });
    return Applied::Done;
}

const CopyRow s_perks = Follows<RecordKind::kPerks>(Players, EveryFrame, &ReadPerks, &ApplyPerks);
} // namespace

#include <AI/AIProcess.h>
#include <Forms/BGSPerk.h>
#include <Forms/TESNPC.h>
#include <Functions/Actor.h>
#include <Memory.h>
#include <Misc/MiddleProcess.h>
#include <RTTI.h>
#include <adapters/Actors/ActorCopies.h>
#include <algorithm>

namespace Coop::Native
{
namespace
{
BGSPerk* Perk(uint32_t aId)
{
    auto* form = TESForm::GetById(aId);
    return form && !form->IsTemporary() && !form->IsDeleted() ? Cast<BGSPerk>(form) : nullptr;
}

void Entries(AIProcess* apProcess, BGSPerk* apPerk, uint8_t aRank, bool aAdd)
{
    // The two process functions select entry points only. Calling ApplyPerkEntry
    // on every entry here would also grant abilities and run quest stages.
    ENGINE_FUNCTION(add, 40022);
    ENGINE_FUNCTION(remove, 40023);
    for (auto* entry : apPerk->entries)
        if (entry && entry->rank + 1 == aRank)
            (aAdd ? add.Get() : remove.Get())(apProcess, entry);
}
} // namespace

bool ActorCopies::SetPerks(ActorLife aBody, Actor& aCopy, const std::map<uint32_t, uint8_t>& aRanks)
{
    const auto found = m_entries.find(aBody.actor);
    if (found == m_entries.end())
        return false;
    auto& copy = found->second;
    auto* base = Cast<TESNPC>(aCopy.baseForm);
    if (copy.key.body != aBody || copy.kind != CopyKind::Player || !copy.body.Matches(&aCopy) ||
        !base || base != copy.base || !base->IsTemporary())
        return false;

    // Appearance can replace the private base without replacing the process.
    // A cell change can replace just the process. Check both before a landing.
    auto& ranks = base->perkRanks;
    auto* process = aCopy.currentProcess;
    if (aRanks.empty() && copy.perks.empty())
        return !ranks.count;
    if (!process || !process->middleProcess)
        return false;
    if (copy.perks == aRanks && ranks.count == aRanks.size() && process->middleProcess->perkEntries)
        return true;
    if (ranks.count && ranks.count != copy.perks.size())
        return false;

    std::vector<PerkRankData> next;
    next.reserve(aRanks.size());
    for (const auto& [id, rank] : aRanks)
    {
        auto* perk = Perk(id);
        if (!perk || !rank)
            return false;
        next.push_back({perk, rank});
    }
    PerkRankData* data{};
    if (!next.empty())
    {
        data = static_cast<PerkRankData*>(Memory::Allocate(next.size() * sizeof(PerkRankData)));
        if (!data)
            return false;
        std::ranges::copy(next, data);
    }

    // 40022 sorts, but does not deduplicate. Withdraw this registration's
    // previous entries even when they came from a now-retired private base.
    for (const auto& [id, rank] : copy.perks)
        if (auto* perk = Perk(id))
            Entries(process, perk, rank, false);
    if (ranks.perkRanks)
        Memory::Free(ranks.perkRanks);
    ranks.perkRanks = data;
    ranks.count = static_cast<uint32_t>(next.size());
    for (const auto& rank : next)
        Entries(process, rank.perk, rank.rank, true);
    copy.perks = aRanks;
    return true;
}
} // namespace Coop::Native

#include <AI/AIProcess.h>
#include <Forms/BGSPerk.h>
#include <Forms/TESNPC.h>
#include <Forms/TESShout.h>
#include <Functions/Actor.h>
#include <Functions/Magic.h>
#include <Memory.h>
#include <Misc/MiddleProcess.h>
#include <RTTI.h>
#include <SaveLoad.h>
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

bool ActorCopies::Trained(ActorLife aBody, const Actor& aCopy) const
{
    const auto found = m_entries.find(aBody.actor);
    if (found == m_entries.end())
        return false;
    const auto& copy = found->second;
    const auto* middle = aCopy.currentProcess ? aCopy.currentProcess->middleProcess : nullptr;
    if (!copy.perks || !middle || copy.key.body != aBody || !copy.body.Matches(&aCopy) ||
        aCopy.baseForm != copy.base || middle != copy.perks->process || middle->perkEntries != copy.perks->entries)
        return false;
    const auto& ranks = copy.base->perkRanks;
    return ranks.perkRanks == copy.perks->ranks && ranks.count == copy.perks->count;
}

void ActorCopies::ClearPerks(ActorLife aBody, Actor& aCopy)
{
    const auto found = m_entries.find(aBody.actor);
    if (found == m_entries.end())
        return;
    auto& copy = found->second;
    if (!copy.perks || copy.key.body != aBody || !copy.body.Matches(&aCopy) || aCopy.baseForm != copy.base)
        return;
    auto& ranks = static_cast<TESNPC*>(aCopy.baseForm)->perkRanks;
    if (ranks.perkRanks != copy.perks->ranks || ranks.count != copy.perks->count)
        return;
    auto* process = aCopy.currentProcess;
    if (process && process->middleProcess && process->middleProcess->perkEntries == copy.perks->entries)
        for (uint32_t i = 0; i < ranks.count; ++i)
            Entries(process, ranks.perkRanks[i].perk, ranks.perkRanks[i].rank, false);
    auto* data = ranks.perkRanks;
    ranks.count = 0;
    ranks.perkRanks = nullptr;
    copy.perks.reset();
    if (data)
        Memory::Free(data);
}

std::optional<uint32_t> ActorCopies::SetPerks(ActorLife aBody, Actor& aCopy, const std::map<uint32_t, uint8_t>& aRanks)
{
    const auto found = m_entries.find(aBody.actor);
    if (found == m_entries.end())
        return {};
    auto& copy = found->second;
    auto* base = Cast<TESNPC>(aCopy.baseForm);
    auto* process = aCopy.currentProcess;
    if (copy.key.body != aBody || copy.kind != CopyKind::Player || !copy.body.Matches(&aCopy) ||
        !base || base != copy.base || !base->IsTemporary() || !process || !process->middleProcess)
        return {};

    auto& ranks = base->perkRanks;
    // 40022 does not deduplicate. Remove only our previous registration.
    ClearPerks(aBody, aCopy);
    if (copy.perks || ranks.count || ranks.perkRanks)
        return {};

    std::vector<PerkRankData> next;
    next.reserve(aRanks.size());
    for (const auto& [id, rank] : aRanks)
    {
        auto* perk = Perk(id);
        if (perk && rank && rank <= perk->ranks)
            next.push_back({perk, rank});
    }
    if (!next.empty())
    {
        auto* data = static_cast<PerkRankData*>(Memory::Allocate(next.size() * sizeof(PerkRankData)));
        if (!data)
            return {};
        std::ranges::copy(next, data);
        ranks.perkRanks = data;
        ranks.count = static_cast<uint32_t>(next.size());
        for (const auto& rank : next)
            Entries(process, rank.perk, rank.rank, true);
    }
    copy.perks = PerkBinding{ranks.perkRanks, ranks.count, process->middleProcess,
                             process->middleProcess->perkEntries};
    return static_cast<uint32_t>(aRanks.size() - next.size());
}

bool ActorCopies::SetShouts(ActorLife aBody, Actor& aCopy, std::span<const uint32_t> aShouts)
{
    const auto found = m_entries.find(aBody.actor);
    if (found == m_entries.end())
        return false;
    const auto& copy = found->second;
    auto* base = Cast<TESNPC>(aCopy.baseForm);
    if (copy.key.body != aBody || copy.kind != CopyKind::Player || !copy.body.Matches(&aCopy) ||
        !base || base != copy.base || !base->IsTemporary())
        return false;

    const auto* game = BGSSaveLoadGame::Get();
    if (!game || game->IsSavingOrLoading())
        return false;
    std::vector<TESShout*> target;
    target.reserve(aShouts.size());
    for (const auto id : aShouts)
    {
        auto* form = TESForm::GetById(id);
        if (!form || form->formType != FormType::Shout || form->IsTemporary() || form->IsDeleted())
            continue;
        if (form->IsStillLoading())
            return false;
        target.push_back(static_cast<TESShout*>(form));
    }

    // Match the owner's order. 14936 can swap in the last slot, so remove only from the end.
    // The actor-level 38719 also fires an equip event. Voice selection belongs to Hands.
    ENGINE_FUNCTION(removeShout, 14936);
    ENGINE_FUNCTION(addShout, 14932);
    size_t keep{};
    auto& list = base->spellList;
    if (const auto* seen = list.lists)
    {
        if (seen->shoultCount && !seen->shouts)
            return false;
        while (keep < seen->shoultCount && keep < target.size() && seen->shouts[keep] == target[keep])
            ++keep;
        for (auto n = seen->shoultCount; n > keep; --n)
            removeShout(&list, seen->shouts[n - 1], false);
    }
    for (auto i = keep; i < target.size(); ++i)
        if (!addShout(&list, target[i]))
            return false;
    return true;
}
} // namespace Coop::Native

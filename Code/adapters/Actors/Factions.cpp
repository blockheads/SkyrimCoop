#include <Actor.h>
#include <ExtraData/ExtraDataList.h>
#include <ExtraData/ExtraFactionChanges.h>
#include <Forms/TESFaction.h>
#include <Forms/TESNPC.h>
#include <Functions/Actor.h>
#include <RTTI.h>
#include <ScopedSet.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <algorithm>
#include <utility>

namespace Coop::Native
{
namespace
{
thread_local Actor* s_writing{};

std::vector<FactionRank> Memberships(const Actor& aActor)
{
    // The reference overrides the base, including an explicit departure (rank -1).
    std::vector<FactionRank> ranks;
    const auto add = [&](const auto& aRow) {
        if (!aRow.faction || aRow.faction->IsTemporary())
            return;
        const auto id = aRow.faction->formID;
        auto it = std::ranges::lower_bound(ranks, id, {}, &FactionRank::faction);
        if (it != ranks.end() && it->faction == id)
            it = ranks.erase(it);
        if (aRow.rank >= 0)
            ranks.insert(it, FactionRank{id, aRow.rank});
    };
    if (const auto* npc = Cast<TESNPC>(aActor.baseForm); npc && npc->actorData.factions.data)
    {
        ranks.reserve(npc->actorData.factions.length);
        for (const auto& row : npc->actorData.factions)
            add(row);
    }
    if (const auto* extra = Cast<ExtraFactionChanges>(aActor.extraData.GetByType(ExtraDataType::Faction));
        extra && extra->entries.data)
        for (const auto& row : extra->entries)
            add(row);
    return ranks;
}

} // namespace

void ActorCopies::FactionChanged(const Actor* apActor)
{
    if (!apActor || apActor == s_writing)
        return;
    const std::lock_guard lock(m_factionLock);
    m_changedFactions.insert(apActor->formID);
}

std::set<uint32_t> ActorCopies::ChangedFactions()
{
    const std::lock_guard lock(m_factionLock);
    return std::exchange(m_changedFactions, {});
}

std::optional<std::vector<FactionRank>> ActorCopies::ReadFactions(const ActorSource& aSource)
{
    const Reference ref(aSource);
    if (auto* actor = ref.Get())
        return Memberships(*actor);
    return {};
}

std::optional<std::vector<FactionRank>> ActorCopies::ReadFactions(const PlaybackActor& aActor)
{
    const auto ref = Resolve(aActor.Key());
    if (auto* actor = ref.Get())
        return Memberships(*actor);
    return {};
}

bool ActorCopies::SetFactions(const PlaybackActor& aActor, std::span<const FactionRank> aRanks)
{
    ENGINE_FUNCTION(remove, 37688);
    for (const auto& [id, rank] : aRanks)
    {
        auto* entry = Find(aActor.Key());
        if (!entry)
            return false;
        const auto ref = entry->Resolve();
        auto* actor = ref.Get();
        if (!actor || (entry->kind == CopyKind::Player &&
                       (!entry->base || actor->baseForm != entry->base || !entry->base->IsTemporary())))
            return false;
        auto* faction = Cast<TESFaction>(TESForm::GetById(id));
        if (!faction || faction->IsTemporary())
            continue;
        const ScopedSet scope(s_writing, actor);
        if (rank < 0)
            remove(actor, faction);
        else
            actor->SetFactionRank(faction, rank);
    }
    return true;
}
} // namespace Coop::Native

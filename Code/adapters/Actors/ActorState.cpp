#include <Actor.h>
#include <ExtraData/ExtraDataList.h>
#include <ExtraData/ExtraFactionChanges.h>
#include <Forms/TESFaction.h>
#include <Forms/TESNPC.h>
#include <Functions/Actor.h>
#include <RTTI.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Outfit.h>
#include <algorithm>
#include <atomic>

namespace Coop::Native
{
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

void ActorCopies::Entry::RestoreState(Actor& aActor, const ActorCondition& aState, std::span<const FactionRank> aRanks)
{
    // A pool write can start a death before the rest of this frame's correction.
    if (aActor.IsDeleted() || aActor.IsDead())
        return;
    // 37951 and the blocking actions in 39004 set these bits without a persistent graph event.
    // Never copy death, reanimation, knockdown, furniture or attack state over a local transition.
    auto& state = aActor.actorState;
    const std::atomic_ref<uint32_t> flags(state.flags1);
    uint32_t before = flags.load(std::memory_order_relaxed);
    uint32_t after{};
    do
    {
        after = (before & ~(1u << 9)) | (uint32_t{aState.sneaking} << 9);
        const auto life = ActorState::LifeStateOf(before);
        if (life == ActorState::kLifeDying || life == ActorState::kLifeDead)
            return;
        if (!aState.dead && (aState.down == 0 || aState.down == 7 || aState.down == 8) &&
            (life == ActorState::kLifeAlive || life == ActorState::kLifeEssentialDown || life == 8))
            after = (after & ~(0xfu << 21)) | (uint32_t{aState.down} << 21);
    } while (before != after && !flags.compare_exchange_weak(before, after, std::memory_order_relaxed));
    const std::atomic_ref<uint32_t> actions(state.flags2);
    if (aState.blocking)
        actions.fetch_or(0x100u, std::memory_order_relaxed);
    else
        actions.fetch_and(~0x100u, std::memory_order_relaxed);

    ENGINE_FUNCTION(remove, 37688);
    for (const auto& [id, rank] : aRanks)
    {
        if (aActor.IsDeleted() ||
            (kind == CopyKind::Player && (!base || aActor.baseForm != base || !base->IsTemporary())))
            return;
        auto* faction = Cast<TESFaction>(TESForm::GetById(id));
        if (!faction || faction->IsTemporary())
            continue;
        if (rank < 0)
            remove(&aActor, faction);
        else
            aActor.SetFactionRank(faction, rank);
    }
}
} // namespace Coop::Native

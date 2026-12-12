#include <Actors/Retirement.h>
#include <algorithm>
#include <fake/FakeCopies.h>
#include <utility>

namespace Coop::Tests
{
std::optional<NativeActor> FakeCopies::Observe(WorldId, SubjectId aId) const
{
    const auto it = actors.find(aId);
    if (it == actors.end())
        return {};
    return it->second;
}

NativeActor* FakeCopies::Resolve(const PlaybackActor& aActor, BuildStep aCall)
{
    calls.push_back(aCall);
    if (const auto run = std::exchange(reenter, {}))
        run();
    const auto it = actors.find(aActor.Key().body.actor);
    if (it == actors.end() || it->second.key != aActor.Key() || refuse == aCall)
        return nullptr;
    return &it->second;
}

void FakeCopies::Create(WorldId aWorld, ActorLife aBody, CopyKind aKind, const Appearance& aLooks)
{
    calls.push_back(BuildStep::Create);
    if (refuse == BuildStep::Create)
        return;
    created[aBody.actor] = aKind;
    const auto form = aKind == CopyKind::Placed ? static_cast<uint32_t>(aBody.actor) : nextForm++;
    if (aKind == CopyKind::Placed && unavailable.contains(form))
    {
        missing[form] = {aWorld, aBody};
        return;
    }
    NativeActor actor{{aWorld, aBody, form, ++registration, 1, 1}, hasProcess};
    actor.looks.base = aLooks.base;
    actors.emplace(aBody.actor, actor);
}

namespace
{
// 37267 retains the allocation in task 80. The controller constructor in 19801 still looks
// up the form by id when the task runs, after SetDelete has made that lookup fail.
struct SpawnedActor
{
    bool disabled{}, queued{}, deleted{};
    [[nodiscard]] bool IsTemporary() const
    {
        return true;
    }
    [[nodiscard]] bool IsDeleted() const
    {
        return deleted;
    }
    [[nodiscard]] bool IsDisabled() const
    {
        return disabled;
    }
    void DisableImpl()
    {
        queued = true;
    }
    void DisableNow()
    {
        disabled = true;
    }
    bool SetDelete(bool aValue)
    {
        deleted = aValue;
        return true;
    }
};
} // namespace

bool FakeCopies::Remove(const NativeActor& aActor)
{
    if (created[aActor.key.body.actor] == CopyKind::Placed)
        return true;
    SpawnedActor copy;
    const bool removed = Native::DeleteSpawned(copy);
    if (copy.deleted)
    {
        deleted.insert(aActor.key.body.actor);
        if (copy.queued || !copy.disabled)
            ++unsafeDisables;
    }
    return removed;
}

bool FakeCopies::Clear(bool aReplaced)
{
    guest = false;
    m_hands.clear();
    std::erase_if(actors, [&](const auto& aRow) { return aReplaced || Remove(aRow.second); });
    return actors.empty();
}

void FakeCopies::Retire(const PlaybackActor& aActor)
{
    if (const auto* actor = Resolve(aActor, BuildStep::Retire); actor && Remove(*actor))
        actors.erase(aActor.Key().body.actor);
}

void FakeCopies::Rebuild(SubjectId aId)
{
    auto& actor = actors.at(aId);
    ++actor.key.model;
    ++actor.key.graph;
    actor.looks.tints.clear();
    actor.hands = {};
    actor.state = {};
}

void FakeCopies::SetAppearance(const PlaybackActor& aActor, const Appearance& aLooks)
{
    if (auto* actor = Resolve(aActor, BuildStep::Appearance))
    {
        const bool changed = actor->looks.race != aLooks.race;
        auto tints = actor->looks.tints;
        actor->looks = aLooks;
        actor->looks.tints = std::move(tints);
        if (changed)
        {
            // SwitchRace (37925) resets state and replaces the graph.
            Rebuild(aActor.Key().body.actor);
            actor->inventory.clear();
        }
    }
}

void FakeCopies::Paint(const PlaybackActor& aActor, const std::vector<Tints::Entry>& aTints)
{
    if (auto* actor = Resolve(aActor, BuildStep::Paint); actor && actor->key.model)
        actor->looks.tints = aTints;
}

void FakeCopies::Dress(const PlaybackActor& aActor, const std::vector<Garment>& aItems)
{
    if (auto* actor = Resolve(aActor, BuildStep::Inventory))
        actor->inventory = aItems;
}

void FakeCopies::Equip(const PlaybackActor& aActor, const Hands& aHands)
{
    if (auto* actor = Resolve(aActor, BuildStep::Hands); actor && actor->process)
        actor->hands = aHands;
}

namespace
{
void Write(ActorPool& aPool, const PoolWrite& aWrite)
{
    // As in FakeActorState, damage cannot heal above the modified maximum.
    switch (aWrite.part)
    {
    case PoolPart::Permanent:
        aPool.current += aWrite.value - aPool.permanent;
        aPool.permanent = aWrite.value;
        break;
    case PoolPart::Temporary:
        aPool.current += aWrite.value - aPool.temporary;
        aPool.temporary = aWrite.value;
        break;
    case PoolPart::Current:
        aPool.current = std::min(aWrite.value, aPool.permanent + aPool.temporary);
        break;
    }
}
} // namespace

void FakeCopies::Restore(const PlaybackActor& aActor, const ActorCondition& aState, std::span<const PoolWrite> aWrites)
{
    auto* actor = Resolve(aActor, BuildStep::State);
    if (!actor || !actor->process)
        return;
    auto next = aState;
    next.health = actor->state.health;
    next.magicka = actor->state.magicka;
    next.stamina = actor->state.stamina;
    for (const auto& write : aWrites)
    {
        valueWrites.push_back(write);
        switch (write.pool)
        {
        case Vital::Health:
            Write(next.health, write);
            break;
        case Vital::Magicka:
            Write(next.magicka, write);
            break;
        case Vital::Stamina:
            Write(next.stamina, write);
            break;
        }
    }
    actor->state = next;
}
} // namespace Coop::Tests

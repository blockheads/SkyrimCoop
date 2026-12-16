#include <Forms/ActorValueInfo.h>
#include <Forms/TESNPC.h>
#include <RTTI.h>
#include <ScopedSet.h>
#include <Utils.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <cmath>
#include <utility>

namespace Coop::Native
{
static_assert(ActorValueInfo::kActorValueCount == kAttributeCount);
static_assert(offsetof(TESActorBase, actorValueOwner) == 0xe8);

namespace
{
using Modifier = ActorValueOwner::ForceMode;
thread_local Actor* s_writing{};
} // namespace

void ActorCopies::ValueChanged(const Actor* apActor, uint32_t aValue, SharedMask aShared)
{
    if (!apActor)
        return;
    const auto jobs = m_jobs.Pin();
    const auto* body = jobs ? jobs->Find(apActor) : nullptr;
    const bool player = apActor->formID == 0x14;
    const ValueSeen seen{.value = aValue,
                         .copy = body != nullptr,
                         .writing = apActor == s_writing,
                         .mode = m_chooseMode(jobs && jobs->guest, player, body != nullptr)};
    // Player skills have a separate owner report. On a copy the same signal repairs training.
    const auto use = DecideValueUse(seen, aShared(player));
    if (use == ValueUse::Rebuild)
        body->changed->store(true, std::memory_order_release);
    if (use != ValueUse::Reconcile && use != ValueUse::Report)
        return;
    const std::lock_guard lock(m_valueLock);
    if (use == ValueUse::Reconcile)
        m_changedValues.copies[body->key.body.actor].set(aValue);
    else
        m_changedValues.local[apActor->formID].set(aValue);
}

ValueChanges ActorCopies::ChangedValues()
{
    const std::lock_guard lock(m_valueLock);
    return std::exchange(m_changedValues, {});
}

std::optional<Attributes> ActorCopies::ReadValues(const ActorSource& aSource, const AttributeMask& aMask,
                                                   bool aSkipDefaults)
{
    const Reference ref(aSource);
    auto* actor = ref.Get();
    if (!actor)
        return {};
    const auto* form = aSkipDefaults ? Cast<TESNPC>(actor->baseForm) : nullptr;
    Attributes values;
    for (uint32_t id = 0; id < kAttributeCount; ++id)
    {
        if (!aMask.test(id))
            continue;
        const auto value = ReadAttribute(*actor, id);
        if (form && value == Attribute{EngineVirtual(form->actorValueOwner).GetValue(id)})
            continue;
        if (value.Finite())
            values.emplace(static_cast<uint8_t>(id), value);
    }
    return values;
}

bool ActorCopies::WriteValues(const PlaybackActor& aActor, const Attributes& aValues, const AttributeMask& aMask)
{
    const auto ref = Resolve(aActor.Key());
    auto* actor = ref.Get();
    if (!actor || !actor->currentProcess)
        return false;
    for (const auto& [id, value] : aValues)
        if (id < aMask.size() && aMask.test(id))
            WriteAttribute(*actor, id, value);
    return true;
}

Attribute ActorCopies::ReadAttribute(const Actor& aActor, uint32_t aId)
{
    return {EngineVirtual(aActor.actorValueOwner).GetBaseValue(aId),
            aActor.GetActorValueModifier(Modifier::PERMANENT, aId),
            aActor.GetActorValueModifier(Modifier::TEMPORARY, aId),
            aActor.GetActorValueModifier(Modifier::DAMAGE, aId)};
}

void ActorCopies::WriteAttribute(Actor& aActor, uint32_t aId, const Attribute& aValue)
{
    const ScopedSet scope(s_writing, &aActor);
    auto& owner = EngineVirtual(aActor.actorValueOwner);
    if (owner.GetBaseValue(aId) != aValue.base)
        owner.SetBaseValue(aId, aValue.base);
    // 38468 adds a delta to one modifier. A total would include the other two.
    const auto set = [&](Modifier aMode, float aWanted) {
        const float delta = aWanted - aActor.GetActorValueModifier(aMode, aId);
        if (delta != 0 && std::isfinite(delta))
            owner.ForceCurrent(aMode, aId, delta);
    };
    set(Modifier::PERMANENT, aValue.permanent);
    set(Modifier::TEMPORARY, aValue.temporary);
    set(Modifier::DAMAGE, aValue.damage);
}
} // namespace Coop::Native

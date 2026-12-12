#include <Forms/ActorValueInfo.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <cmath>
#include <utility>

namespace Coop::Native
{
static_assert(ActorValueInfo::kActorValueCount == kAttributeCount);

ValueChanges ActorCopies::ChangedValues()
{
    const std::lock_guard lock(m_valueLock);
    return std::exchange(m_changedValues, {});
}

std::optional<Attributes> ActorCopies::ReadValues(const ActorSource& aSource, const AttributeMask& aMask)
{
    const Reference ref(aSource);
    auto* actor = ref.Get();
    if (!actor)
        return {};
    Attributes values;
    for (uint32_t i = 0; i < kAttributeCount; ++i)
        if (aMask.test(i))
        {
            const Attribute value{actor->GetActorPermanentValue(i), actor->GetActorValue(i)};
            if (std::isfinite(value.permanent) && std::isfinite(value.current))
                values.emplace(static_cast<uint8_t>(i), value);
        }
    return values;
}

bool ActorCopies::WriteValues(const PlaybackActor& aActor, const Attributes& aValues)
{
    const auto ref = Resolve(aActor.Key());
    auto* actor = ref.Get();
    if (!actor || !actor->currentProcess)
        return false;
    for (const auto& [id, value] : aValues)
    {
        // ForceActorValue subtracts the copy's current total, including any local equipment.
        actor->ForceActorValue(ActorValueOwner::ForceMode::PERMANENT, id, value.permanent);
        actor->ForceActorValue(ActorValueOwner::ForceMode::TEMPORARY, id, value.current);
    }
    return true;
}
} // namespace Coop::Native

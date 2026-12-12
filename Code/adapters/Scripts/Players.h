#pragma once
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <scripts/SpatialTypes.h>

namespace Coop::Native
{
// Only touch the registration and its strong handle. The frame registry belongs to BetweenFrames.
template <class Read>
double Measure(const ActorCopies& aCopies, const ScriptView& aView, ActorLife aOnly, SpatialTest aTest,
               const Read& aRead)
{
    SpatialAnswer answer(aTest);
    for (const auto& member : aView.party)
    {
        if (!SpatialQuestion::Includes(member, aOnly))
            continue;
        const bool local = member.player == aView.local;
        const auto held = !local && member.copy && member.handle
                              ? Reference(member.handle, nullptr, member.copy->form)
                              : Reference{};
        auto* actor = local ? PlayerCharacter::Get() : held.Get();
        if (!actor || (!local && aCopies.Key(actor) != member.copy))
            continue;
        answer.Include(static_cast<double>(aRead(actor)));
        if (answer.Complete())
            break;
    }
    return answer.value;
}
} // namespace Coop::Native

#include <algorithm>
#include <cmath>
#include <copy/rules/Attributes.h>

namespace Coop
{
namespace
{
AttributeMask Shared(bool aPlayer)
{
    AttributeMask mask;
    mask.set();
    // Player skills include the base as well, and travel with perks. Vitals have three components.
    if (aPlayer)
        for (unsigned id = 6; id <= 23; ++id)
            mask.reset(id);
    for (const auto pool : {Vital::Health, Vital::Magicka, Vital::Stamina})
        mask.reset(static_cast<unsigned>(pool));
    // Derived from local inventory, separate invisibility presentation, Dragon Souls (38505
    // fires a player reward), the local grab controller and the unused slot.
    for (const auto id : {31u, 54u, 133u, 160u, 161u, 162u})
        mask.reset(id);
    return mask;
}
} // namespace

const AttributeMask& SharedValues(bool aPlayer)
{
    static const auto player = Shared(true);
    static const auto npc = Shared(false);
    return aPlayer ? player : npc;
}

bool AcceptValues(PlayerId aSender, const ActorRole* apRole, const AttributeChanges& aChange)
{
    if (!apRole || apRole->body != aChange.body || apRole->owner != aSender || aChange.values.empty())
        return false;
    const auto& mask = SharedValues(apRole->player);
    return std::ranges::all_of(aChange.values, [&](const auto& entry) {
        const auto& [id, value] = entry;
        return id < mask.size() && mask.test(id) && std::isfinite(value.permanent) && std::isfinite(value.current);
    });
}

void MergeValues(Attributes& aHeld, const Attributes& aChanges)
{
    for (const auto& [id, value] : aChanges)
        aHeld[id] = value;
}
} // namespace Coop

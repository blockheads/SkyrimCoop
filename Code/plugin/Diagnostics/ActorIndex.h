#pragma once

#include <copy/CopyTypes.h>
#include <core/rules/NpcSubject.h>
#include <map>

namespace Diagnostics
{
// Snapshots pair by subject across machines. Skyrim's temporary form IDs are local.
struct ActorLink
{
    Coop::ActorLife body;
    bool copy{}, player{};
};

using ActorIndex = std::map<uint32_t, ActorLink>;

[[nodiscard]] inline ActorIndex IndexActors(const Coop::CopyView* apView)
{
    ActorIndex result;
    if (!apView)
        return result;
    result.emplace(Coop::kPlayerRef, ActorLink{apView->local, false, true});
    for (const auto& [id, row] : apView->actors)
    {
        const auto body = row.record.actor.body;
        if (row.record.owner != apView->here)
        {
            if (row.binding && row.binding->world == apView->world && row.binding->body == body && row.binding->form)
                result.emplace(row.binding->form, ActorLink{body, true, row.record.player});
        }
        else if (!row.record.player && apView->here == apView->host &&
                 Coop::NpcSubject(static_cast<uint32_t>(id)) == id)
            result.emplace(static_cast<uint32_t>(id), ActorLink{body});
    }
    return result;
}
} // namespace Diagnostics

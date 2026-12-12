#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Functions/References.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Scripts/Dispatch.h>
#include <vector>

namespace Coop::Native
{
namespace
{
struct Origin
{
    uint32_t cell{}, space{};
    float x{}, y{}, z{};
};

uint32_t Space(const TESObjectCELL& aCell)
{
    return !aCell.IsInterior() && aCell.worldspace ? aCell.worldspace->formID : 0;
}

Origin Source(uint32_t aHandle)
{
    ENGINE_FUNCTION(lookup, 17201);
    TESObjectREFR* source{};
    lookup(aHandle, source);
    Origin result;
    if (source)
    {
        if (!source->IsDeleted() && source->parentCell)
            result = {source->parentCell->formID, Space(*source->parentCell), source->position.x,
                      source->position.y, source->position.z};
        source->handleRefObject.DecRefHandle();
    }
    return result;
}

bool Comparable(const Origin& aSource, const TESObjectCELL& aOther)
{
    return aSource.cell == aOther.formID || (aSource.space && aSource.space == Space(aOther));
}
} // namespace

uint32_t Dispatch::CastTarget(const ScriptView& aView, ScriptCause& aCause, uint32_t aSource) const
{
    const auto* chosen = aView.Directed(aCause, {});
    if (!chosen)
        return 0;
    if (chosen->player != aCause.line.player)
    {
        const auto origin = Source(aSource);
        if (origin.cell)
        {
            std::vector<ScriptRange> distances;
            for (const auto& member : aView.party)
            {
                if (!member.alive)
                    continue;
                const bool local = member.player == aView.local;
                if (!local && (!member.copy || !member.handle))
                    continue;
                const auto ref = local ? Reference{} : Reference(member.handle, nullptr, member.copy->form);
                auto* actor = local ? static_cast<Actor*>(PlayerCharacter::Get()) : ref.Get();
                if (!actor || (!local && m_actors.Key(actor) != member.copy) || !actor->parentCell ||
                    !Comparable(origin, *actor->parentCell))
                    continue;
                const float x = origin.x - actor->position.x;
                const float y = origin.y - actor->position.y;
                const float z = origin.z - actor->position.z;
                distances.push_back({member.player, x * x + y * y + z * z});
            }
            chosen = aView.Directed(aCause, distances);
        }
    }
    if (!chosen)
        return 0;
    aCause.line.player = chosen->player;
    aCause.line.character = chosen->body;
    if (chosen->player == aView.local)
    {
        const auto* player = PlayerCharacter::Get();
        return player ? player->GetHandle().handle.iBits : 0;
    }
    if (!chosen->copy || !chosen->handle)
        return 0;
    const Reference ref(chosen->handle, nullptr, chosen->copy->form);
    return ref.Get() && m_actors.Key(ref.Get()) == chosen->copy ? chosen->handle : 0;
}
} // namespace Coop::Native

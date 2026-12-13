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
    if (!aHandle)
        return {};
    ENGINE_FUNCTION(lookup, 17201);
    TESObjectREFR* source{};
    lookup(aHandle, source);
    Origin result;
    if (source)
    {
        if (!source->IsDeleted() && source->parentCell)
            result = {source->parentCell->formID, Space(*source->parentCell), source->position.x, source->position.y,
                      source->position.z};
        source->handleRefObject.DecRefHandle();
    }
    return result;
}

bool Comparable(const Origin& aSource, const TESObjectCELL& aOther)
{
    return aSource.cell == aOther.formID || (aSource.space && aSource.space == Space(aOther));
}
} // namespace

std::vector<ScriptRange> Dispatch::PlayerRanges(const ScriptView& aView, uint32_t aSource) const
{
    const auto origin = Source(aSource);
    std::vector<ScriptRange> ranges;
    ranges.reserve(aView.party.size());
    for (const auto& member : aView.party)
    {
        if (!member.alive)
            continue;
        const bool local = member.player == aView.local;
        const auto key = member.copy.value_or(ActorKey{});
        if (!local && (!key.form || !member.handle))
            continue;
        const auto ref = local ? Reference{} : Reference(member.handle, nullptr, key.form);
        auto* actor = local ? static_cast<Actor*>(PlayerCharacter::Get()) : ref.Get();
        if (!actor || (!local && m_actors.Key(actor) != member.copy))
            continue;
        auto& target = ranges.emplace_back(member.player);
        if (!origin.cell || !actor->parentCell || !Comparable(origin, *actor->parentCell))
            continue;
        const float x = origin.x - actor->position.x;
        const float y = origin.y - actor->position.y;
        const float z = origin.z - actor->position.z;
        target.squared = x * x + y * y + z * z;
    }
    return ranges;
}

uint32_t Dispatch::CastTarget(const ScriptView& aView, ScriptCause& aCause, uint32_t aSource) const
{
    const auto* chosen = aView.Directed(aCause, PlayerRanges(aView, aSource));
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

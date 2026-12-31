#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Functions/References.h>
#include <adapters/Scripts/Dispatch.h>
#include <adapters/Scripts/Players.h>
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
    const HeldRef held(aHandle);
    const auto* source = held.Get();
    if (!source || source->IsDeleted() || !source->parentCell)
        return {};
    return {source->parentCell->formID, Space(*source->parentCell), source->position.x, source->position.y,
            source->position.z};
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
        const MemberActor known(m_actors, aView, &member);
        const auto* actor = known.Get();
        if (!actor)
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
    const MemberActor known(m_actors, aView, chosen);
    const auto* actor = known.Get();
    return actor ? actor->GetHandle().handle.iBits : 0;
}
} // namespace Coop::Native

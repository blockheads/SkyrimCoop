#include <death/rules/Casters.h>
#include <death/rules/Recovery.h>

namespace Coop
{
CasterRecovery RecoverCaster(bool aCommands, bool aDead, std::optional<bool> aStillDead)
{
    if (!aCommands)
        return CasterRecovery::Stop;
    if (!aDead)
        return CasterRecovery::Renew;
    if (!aStillDead)
        return CasterRecovery::Stand;
    return *aStillDead ? CasterRecovery::Stop : CasterRecovery::RestoreGraph;
}

namespace
{
const ActorKey* CasterBinding(const Representation& aRow)
{
    if (!aRow.record.player || !aRow.binding || aRow.binding->body != aRow.record.actor.body)
        return nullptr;
    return &*aRow.binding;
}
} // namespace

std::optional<ActorKey> DepartingCaster(const CopyView& aView, PlayerId aGone)
{
    for (const auto& [id, row] : aView.actors)
        if (row.record.owner == aGone)
            if (const auto* key = CasterBinding(row))
                return *key;
    return {};
}

std::optional<ActorKey> RetainCaster(const CopyView& aView, PlayerId aPlayer, ActorLife aNext,
                                     const Representation* apRow, bool aCommands)
{
    if (aView.here != aView.host || aPlayer == aView.here || !aCommands || !apRow || apRow->record.owner != aPlayer)
        return {};
    const auto* key = CasterBinding(*apRow);
    if (!key || NextLife(key->body) != aNext)
        return {};
    return *key;
}

CasterStep FollowCaster(PlayerId aPlayer, const ActorKey& aCaster, const Representation* apRow)
{
    if (!apRow || apRow->record.actor.body == aCaster.body)
        return CasterStep::Keep;
    const auto& record = apRow->record;
    return record.player && record.owner == aPlayer && NextLife(aCaster.body) == record.actor.body ? CasterStep::Return
                                                                                                   : CasterStep::Drop;
}

std::vector<ActorKey> AbandonedCasters(const CopyView& aView, std::span<const ActorKey> aDeparted,
                                       const std::map<PlayerId, ActorKey>& aRetained)
{
    if (aView.here != aView.host)
        return {};
    std::vector<ActorKey> casters{aDeparted.begin(), aDeparted.end()};
    for (const auto& [player, caster] : aRetained)
        casters.push_back(caster);
    for (const auto& [id, row] : aView.actors)
        if (const auto* key = CasterBinding(row); key && !aRetained.contains(row.record.owner))
            casters.push_back(*key);
    return casters;
}
} // namespace Coop

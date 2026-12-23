#include <core/Lookup.h>
#include <utility>
#include <world/HostObjects.h>
#include <world/rules/Console.h>

namespace Coop
{
void HostObjects::DiscardPlaced(GameLoop, ObjectAddress aAddress)
{
    const auto id = Id(aAddress.form);
    if (id.birth != ActionId{} && CreatedAddress(id) == aAddress)
        Gone(id.form);
}

void HostObjects::DisablePlaced(GameLoop, WorldPort& aPort, ObjectId aId)
{
    // Read verifies both the original birth and the handle currently bound to this form.
    const auto object = Read(aPort, aId);
    if (!object || object->state.flags.deleted || object->state.flags.disabled)
        return;
    ObjectReport hide{aId, object->base, {}, ObjectFlags, object->state};
    hide.state.flags.disabled = true;
    aPort.Apply(object->address, hide, {ObjectFlags});
    Capture(aPort, {aId.form, ObjectFlags});
}

void HostObjects::Command(GameLoop, PlayerId aSender, const ActorFacts& aPlayer, WorldCommand aCommand)
{
    (MayEdit(aSender, aPlayer, aCommand) ? m_commands : m_refused).push_back(aCommand);
}

std::vector<GroundStack> HostObjects::Commands(GameLoop, WorldPort& aPort)
{
    std::vector<GroundStack> drops;
    for (const auto& command : std::exchange(m_refused, {}))
        aPort.Refused(command);
    for (const auto& command : std::exchange(m_commands, {}))
    {
        const auto* player = Find(m_players, command.player.actor);
        if (!player || player->first != command.player)
        {
            aPort.Refused(command);
            continue;
        }
        if (command.op == WorldOp::Place)
        {
            const auto point = aPort.SpawnLocation(command.player, player->second == m_here, command.form);
            if (!point || !point->site.WellFormed())
            {
                aPort.Refused(command);
                continue;
            }
            if (point->loose)
                drops.push_back({{StackKey{ItemId{command.form}}, command.count}, point->site});
            else
                // The census announces each new NPC, and 13723's own hook each new object.
                for (uint8_t i = 0; i < command.count; ++i)
                    aPort.Spawn(command.form, point->site);
            continue;
        }
        const ObjectId id{command.form};
        const auto object = Read(aPort, id);
        if (!object || !object->base || object->state.flags.deleted)
        {
            aPort.Refused(command);
            continue;
        }
        ObjectReport desired{id, object->base, {}, ObjectFlags, object->state};
        desired.state.flags.disabled = command.op == WorldOp::Disable;
        aPort.Apply(object->address, desired, {ObjectFlags});
        Capture(aPort, {command.form, ObjectFlags});
    }
    return drops;
}
} // namespace Coop

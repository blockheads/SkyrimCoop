#include <core/Lookup.h>
#include <utility>
#include <world/HostObjects.h>
#include <world/rules/Console.h>

namespace Coop
{
void HostObjects::Command(GameLoop, PlayerId aSender, const ActorFacts& aPlayer, WorldCommand aCommand)
{
    if (MayEdit(aSender, aPlayer, aCommand))
        m_commands.push_back(aCommand);
}

std::vector<GroundStack> HostObjects::Commands(GameLoop, WorldPort& aPort)
{
    std::vector<GroundStack> drops;
    for (const auto& command : std::exchange(m_commands, {}))
    {
        const auto* player = Find(m_players, command.player.actor);
        if (!player || player->first != command.player)
            continue;
        if (command.op == WorldOp::PlaceMarker || command.op == WorldOp::HideMarker)
        {
            Marker(aPort, player->second, command);
            continue;
        }
        if (command.op == WorldOp::Place)
        {
            const auto point = aPort.SpawnLocation(command.player, player->second == m_here, command.form);
            if (!point || !point->site.WellFormed())
                continue;
            if (point->npc)
            {
                // The ordinary census announces each new life after Skyrim finishes constructing it.
                for (uint8_t i = 0; i < command.count; ++i)
                    aPort.SpawnNpc(command.form, point->site);
            }
            else
                drops.push_back({{StackKey{ItemId{command.form}}, command.count}, point->site});
            continue;
        }
        const ObjectId id{command.form};
        const auto object = Read(aPort, id);
        if (!object || !object->base || object->state.flags.deleted)
            continue;
        ObjectReport desired{id, object->base, {}, ObjectFlags, object->state};
        desired.state.flags.disabled = command.op == WorldOp::Disable;
        aPort.Apply(object->address, desired, {ObjectFlags});
        Capture(aPort, {command.form, ObjectFlags});
    }
    return drops;
}
} // namespace Coop

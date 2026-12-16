#include <core/Lookup.h>
#include <utility>
#include <world/HostObjects.h>
#include <world/rules/Console.h>

namespace Coop
{
void HostObjects::DiscardPlaced(GameLoop, ObjectAddress aAddress)
{
    const auto id = Id(aAddress.form);
    if (DiscardPlacement(id, CreatedAddress(id), aAddress))
        Gone(id.form);
}

void HostObjects::DisablePlaced(GameLoop, WorldPort& aPort, ObjectId aId)
{
    // Read verifies both the original birth and the handle currently bound to this form.
    const auto object = Read(aPort, aId);
    const auto hide = DisablePlacement(aId, object);
    if (!hide || !object)
        return;
    aPort.Apply(object->address, *hide, {ObjectFlags});
    Capture(aPort, {aId.form, ObjectFlags});
}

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
        const auto step = PlanWorldCommand(command, player);
        if (step == WorldCommandStep::Ignore || !player)
            continue;
        if (step == WorldCommandStep::Place)
        {
            const auto point = aPort.SpawnLocation(command.player, player->second == m_here, command.form);
            const auto placement = PlaceCommand(command, point);
            if (!point)
                continue;
            for (uint8_t i = 0; i < placement.npcs; ++i)
                aPort.SpawnNpc(command.form, point->site);
            if (placement.drop)
                drops.push_back(*placement.drop);
            continue;
        }
        const auto object = Read(aPort, {command.form});
        const auto desired = EditCommand(command, object);
        if (!desired || !object)
            continue;
        aPort.Apply(object->address, *desired, {ObjectFlags});
        Capture(aPort, {command.form, ObjectFlags});
    }
    return drops;
}
} // namespace Coop

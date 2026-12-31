#include <copy/CopyTypes.h>
#include <core/Lookup.h>
#include <tools/DeveloperPort.h>
#include <tools/PartyTools.h>
#include <utility>

namespace Coop
{
namespace
{
void Spawn(DeveloperPort& aPort, const Dev::Command& aCommand, const CopyView& aView, ActorLife aAt)
{
    const ActorKey* copy = nullptr;
    if (aAt != aView.local)
    {
        const auto* actor = Find(aView.actors, aAt.actor);
        if (!actor || !actor->binding || actor->binding->body != aAt || !actor->record.player)
            return;
        copy = &*actor->binding;
    }
    if (Dev::IsPartyHorse(aCommand))
        return aPort.Horses(copy, {aCommand.form, Dev::kPlayerHorseFaction, Dev::kPlayerFaction, aCommand.count});
    if (const auto name = Dev::ConsoleName(aPort.ReferenceId(copy), kPlayerRef))
        for (const auto& line : Dev::WorldLines(aCommand, *name))
            aPort.Console(line);
}

void Apply(DeveloperPort& aPort, const Dev::Command& aCommand)
{
    using enum Dev::Kind;
    if (aCommand.kind == KillAll)
        return aPort.KillHostiles();
    if (aCommand.kind == God || aCommand.kind == Reset)
    {
        const bool current = aPort.GodMode();
        if (const auto god = Dev::GodAfter(aCommand, current); god && *god != current)
            aPort.GodMode(*god);
    }
    if (aCommand.kind == KillMove || aCommand.kind == Reset)
        aPort.KillMoveChance(aCommand.odds);
    for (const auto& line : Dev::PlayerLines(aCommand))
        aPort.Console(line);
}
} // namespace

void PartyTools::RunCommands(GameLoop, DeveloperPort* apPort, const CopyView& aView)
{
    if (m_commands.empty())
        return;
    const auto commands = std::exchange(m_commands, {});
    if (!apPort || !m_session.AcceptingInput())
        return;
    for (const auto& [command, at] : commands)
    {
        if (command.kind == Dev::Kind::Spawn)
            Spawn(*apPort, command, aView, at);
        else
            Apply(*apPort, command);
    }
}
} // namespace Coop

#include <game/Game.h>
#include <game/GameInput.h>
#include <maps/rules/Map.h>
#include <world/rules/Visuals.h>

namespace Coop
{
void GameInput::PrepareLoad()
{
    // Cell initialization runs during the native load, before another frame can install the new inbox.
    if (loot == LootWorld::Joining)
        loot = LootWorld::Guest;
    replaced = true;
}

void GameInput::OpenHolder(HolderInput aOpen)
{
    if (aOpen.menu.handle && !aOpen.barter && loot == LootWorld::Guest)
        aOpen.list = std::make_shared<HolderList>(aOpen.menu.handle);
    m_list.store(aOpen.list);
    holders.Post(std::move(aOpen));
}

bool GameInput::CanTransfer(uint32_t aHandle) const
{
    if (!aHandle || !CanControl())
        return false;
    if (loot != LootWorld::Guest)
        return true;
    const auto list = m_list.load();
    return list && list->handle == aHandle && list->ready;
}

void GameInput::MoveNpc(const NpcMove& aMove)
{
    if (const auto world = objects.load(); world && CanAct())
        world->MoveNpc(aMove);
}

void GameInput::PlayedSubgraph(uint32_t aHandle, std::string aName, const ScriptCause& aCause)
{
    const auto world = objects.load();
    if (world && CanAct() && !aCause.setup && RelayVisual(world->Hosting(), false, true, aCause.personal))
        world->Visual({.target = aHandle, .viewer = aCause.line.character, .subgraph = std::move(aName)});
}

void GameInput::PublishLife(const Game& aGame)
{
    const auto journal = aGame.JournalInput();
    if (quests.load() != journal)
        quests.store(journal);
    const auto calls = aGame.ScriptInput();
    if (scripts.load() != calls)
        scripts.store(calls);
    if (screens.load() != aGame.ScreenInput())
    {
        screens.store(aGame.ScreenInput());
        screen.store(aGame.Screen());
    }
    const auto controls = aGame.Life().Controls();
    if (death.load() != controls)
        death.store(controls);
    fallen = aGame.Life().Screen().visible;
}

void GameInput::ScriptMove(const QueuedMove& aMove, bool aParty)
{
    if (const auto gate = travel.load(); gate && CanAct())
    {
        if (aParty)
            gate->Story(aMove);
        else
            gate->Mirrored(aMove);
    }
}

bool GameInput::PickPin(std::optional<MapPoint> aPin)
{
    if (!CanControl() || !ValidMapChange({{}, aPin}))
        return false;
    pins.Post(aPin);
    return true;
}

void GameInput::Deliver(Game& aGame, bool aReady)
{
    const auto world = aReady ? aGame.Objects().Inputs() : nullptr;
    if (objects.load() != world)
        objects.store(world);
    const auto current = aReady ? aGame.Rides().Inputs() : nullptr;
    if (rides.load() != current)
        rides.store(current);
    if (aReady)
    {
        const auto gate = aGame.Trips().Gate();
        if (travel.load() != gate)
            travel.store(gate);
    }
    for (const auto& move : moves.Drain())
        if (aReady && CanAct())
            aGame.MoveGuest(move);
    for (const auto& pin : pins.Drain())
        aGame.Maps().Pick(pin, aReady && CanControl());
    for (const auto event : markers.Drain())
        if (aReady && CanAct())
            aGame.Maps().Changed(event);
    for (const auto& [player, target] : followerPresses.Drain())
        if (aReady && CanControl())
            aGame.Companions().Press(player, target);
    for (const auto& event : followerEvents.Drain())
        if (aReady && CanAct())
            aGame.FollowerChanged(event);
    for (const auto& vote : votes.Drain())
        if (aReady && CanAct() && (!fallen || vote.action == DialogueAction::Force))
            aGame.Conversations().Vote(vote);
    for (auto& part : speech.Drain())
        if (aReady && CanAct())
            aGame.Spoken(std::move(part));
    for (const auto object : appeared.Drain())
    {
        aGame.Items().Appeared(aGame.World(), object);
        if (object <= SubjectId{UINT32_MAX})
        {
            aGame.Holders().Changed(static_cast<uint32_t>(object));
            aGame.Objects().Appeared(static_cast<uint32_t>(object));
        }
    }
    for (const auto object : picks.Drain())
        aGame.Items().PlacedPicked(object);
    for (const auto& item : deleted.Drain())
        aGame.Items().PlacedDeleted(item);
    for (const auto form : holderChanges.Drain())
        aGame.Holders().Changed(form);
    for (const auto form : holderRolls.Drain())
        aGame.Holders().Rolled(form);
    if (readersFinished.exchange(false))
        aGame.Items().ReadersFinished();
    if (cellLoaded.exchange(false))
    {
        aGame.Items().CellLoaded();
        aGame.Objects().CellLoaded();
    }
    for (const auto& lesson : tuition.Drain())
        if (aReady && CanAct())
            aGame.Trained(lesson);
    for (const auto drop : drops.Drain())
        if (aReady && CanAct())
            aGame.Items().Dropped(drop);
    if (reviewBag.exchange(false))
        aGame.Items().ReviewBag();
    for (const auto item : changed.Drain())
        aGame.Items().StackChanged(item);
    for (const auto& spell : weather.Drain())
        if (aReady && CanAct())
            aGame.Time().CastWeather(spell);
    for (const auto choice : rest.Drain())
    {
        if (!aReady || !CanControl())
            continue;
        if (choice)
            aGame.Time().Choose(*choice);
        else
            aGame.Time().Cancel();
    }
    for (auto& input : holders.Drain())
    {
        if (!aReady || !CanControl())
            continue;
        // A dose or charge may have changed in place. Inventory reports the base before the press.
        if (input.move && input.move->action.store)
            aGame.Items().StackChanged(input.move->stack.item.base);
        aGame.Holders().Use(std::move(input));
    }
    if (aReady)
    {
        for (const auto object : pickups.Drain())
            if (!fallen)
                aGame.Items().PickUp(object);
        for (const auto object : grabs.Drain())
            if (!fallen)
                aGame.Items().Grabbed(object);
    }
}
} // namespace Coop

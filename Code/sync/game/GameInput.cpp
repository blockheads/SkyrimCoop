#include <dialogue/rules/Participation.h>
#include <game/Game.h>
#include <game/GameInput.h>
#include <holders/rules/Access.h>
#include <maps/rules/Map.h>
#include <world/rules/Visuals.h>

namespace Coop
{
void GameInput::PrepareLoad()
{
    // Cell initialization runs during the native load, before another frame can install the new inbox.
    const auto before = loot.load();
    const auto after = LootOnLoad(before);
    if (after != before)
        loot = after;
    replaced = true;
}

void GameInput::OpenHolder(HolderInput aOpen)
{
    if (RequestHolderList(loot, aOpen.menu.handle, aOpen.barter.has_value()))
        aOpen.list = std::make_shared<HolderList>(aOpen.menu.handle);
    m_list.store(aOpen.list);
    holders.Post(std::move(aOpen));
}

bool GameInput::CanTransfer(uint32_t aHandle) const
{
    const auto list = m_list.load();
    return CanTransferStack(loot, CanControl(), aHandle, list ? list->handle : 0, list && list->ready);
}

void GameInput::MoveNpc(const NpcMove& aMove)
{
    if (const auto world = objects.load(); world && CanAct())
        world->MoveNpc(aMove);
}

void GameInput::PlayedSubgraph(uint32_t aHandle, std::string aName, const ScriptCause& aCause)
{
    const auto world = objects.load();
    if (world && CanAct() && RelayVisual(world->Hosting(), false, true, aCause.personal, aCause.setup))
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
        aGame.Maps().Pick(pin, ControlState().Interact(aReady));
    for (const auto event : markers.Drain())
        if (aReady && CanAct())
            aGame.Maps().Changed(event);
    for (const auto& [player, target] : followerPresses.Drain())
        if (ControlState().Interact(aReady))
            aGame.Companions().Press(player, target);
    for (const auto& event : followerEvents.Drain())
        if (aReady && CanAct())
            aGame.FollowerChanged(event);
    for (const auto& vote : votes.Drain())
        if (DeliverVote(ControlState(), aReady, vote.action))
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
    for (const auto form : holderChanges.Drain())
        aGame.Holders().Changed(form);
    if (readersFinished.exchange(false))
        aGame.Items().ReadersFinished();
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
        if (!ControlState().Interact(aReady))
            continue;
        if (choice)
            aGame.Time().Choose(*choice);
        else
            aGame.Time().Cancel();
    }
    for (auto& input : holders.Drain())
    {
        if (!ControlState().Interact(aReady))
            continue;
        // A dose or charge may have changed in place. Inventory reports the base before the press.
        if (input.move && input.move->action.store)
            aGame.Items().StackChanged(input.move->stack.item.base);
        aGame.Holders().Use(std::move(input));
    }
    if (ControlState().Pickup(aReady) != PickupQueue::Keep)
    {
        for (const auto object : pickups.Drain())
            if (ControlState().Pickup(aReady) == PickupQueue::Deliver)
                aGame.Items().PickUp(object);
    }
}
} // namespace Coop

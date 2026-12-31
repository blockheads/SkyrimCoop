#include <game/Game.h>
#include <game/GameInput.h>
#include <maps/rules/Map.h>
#include <world/rules/Visuals.h>

namespace Coop
{
namespace
{
// Another thread may be using the old inbox. Store only a change.
template <class T> void Offer(std::atomic<std::shared_ptr<T>>& aSlot, std::type_identity_t<std::shared_ptr<T>> aInbox)
{
    if (aSlot.load() != aInbox)
        aSlot.store(std::move(aInbox));
}

// Empties an inbox and uses what it held only while its gate is open.
template <class T, class Open, class Use> void Each(Posted<T>& aInbox, const Open& aOpen, const Use& aUse)
{
    for (auto&& input : aInbox.Drain())
        if (aOpen())
            aUse(input);
}
} // namespace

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
    Offer(quests, aGame.JournalInput());
    Offer(scripts, aGame.ScriptInput());
    if (screens.load() != aGame.ScreenInput())
    {
        screens.store(aGame.ScreenInput());
        screen.store(aGame.Screen());
    }
    Offer(death, aGame.Life().Controls());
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
    Offer(objects, aReady ? aGame.Objects().Inputs() : nullptr);
    Offer(rides, aReady ? aGame.Rides().Inputs() : nullptr);
    if (aReady)
        Offer(travel, aGame.Trips().Gate());
    const auto acts = [&] { return aReady && CanAct(); };
    const auto controls = [&] { return aReady && CanControl(); };
    Each(moves, acts, [&](const auto& aMove) { aGame.MoveGuest(aMove); });
    for (const auto& pin : pins.Drain())
        aGame.Maps().Pick(pin, controls());
    Each(markers, acts, [&](auto aMarker) { aGame.Maps().Changed(aMarker); });
    Each(followerPresses, controls, [&](const auto& aPress) { aGame.Companions().Press(aPress.first, aPress.second); });
    Each(followerEvents, acts, [&](const auto& aEvent) { aGame.FollowerChanged(aEvent); });
    Each(votes, acts, [&](const auto& aVote) {
        if (!fallen || aVote.action == DialogueAction::Force)
            aGame.Conversations().Vote(aVote);
    });
    Each(speech, acts, [&](auto& aPart) { aGame.Spoken(std::move(aPart)); });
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
    Each(tuition, acts, [&](const auto& aLesson) { aGame.Trained(aLesson); });
    Each(drops, acts, [&](const auto& aDrop) { aGame.Items().Dropped(aDrop); });
    if (reviewBag.exchange(false))
        aGame.Items().ReviewBag();
    for (const auto item : changed.Drain())
        aGame.Items().StackChanged(item);
    Each(weather, acts, [&](const auto& aSpell) { aGame.Time().CastWeather(aSpell); });
    Each(rest, controls, [&](const auto& aChoice) {
        if (aChoice)
            aGame.Time().Choose(*aChoice);
        else
            aGame.Time().Cancel();
    });
    Each(holders, controls, [&](auto& aInput) {
        // A dose or charge may have changed in place. Inventory reports the base before the press.
        if (aInput.move && aInput.move->action.store)
            aGame.Items().StackChanged(aInput.move->stack.item.base);
        aGame.Holders().Use(std::move(aInput));
    });
    if (!aReady)
        return;
    const auto stands = [&] { return !fallen; };
    Each(pickups, stands, [&](auto aObject) { aGame.Items().PickUp(aObject); });
    Each(grabs, stands, [&](auto aObject) { aGame.Items().Grabbed(aObject); });
}
} // namespace Coop

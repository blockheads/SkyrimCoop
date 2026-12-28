#pragma once
#include <Values/Identity.h>
#include <atomic>
#include <core/Posted.h>
#include <dialogue/DialogueCallbacks.h>
#include <followers/FollowerTypes.h>
#include <holders/HolderTypes.h>
#include <inventory/InventoryTypes.h>
#include <maps/MapTypes.h>
#include <memory>
#include <scripts/ScriptCallbacks.h>
#include <time/TimeTypes.h>
#include <travel/TravelTypes.h>

namespace Coop
{
class Game;
class WorldInput;
class DeathControls;
class QuestInput;
class RideInputs;
class TravelGate;
class ScreenPlayback;
// A callback holds an inbox for one world, never a Game or an engine reference.
struct GameInput final : DialogueCallbacks, ScriptGate
{
    std::atomic<std::shared_ptr<WorldInput>> objects;
    void MoveNpc(const NpcMove& aMove) override;
    void PlayedSubgraph(uint32_t aHandle, std::string aName, const ScriptCause& aCause) override;
    std::atomic<std::shared_ptr<DeathControls>> death;
    std::atomic<bool> fallen;
    [[nodiscard]] bool PickPin(std::optional<MapPoint> aPin);
    Posted<uint32_t> markers;
    Posted<SubjectId> pickups;
    Posted<SubjectId> grabs;
    Posted<NativeDrop> drops;
    Posted<SubjectId> appeared;
    Posted<SubjectId> picks; // The host's picks of placed leveled items (CHANGE_REFR_BASEOBJECT on XLIB).
    Posted<LooseItem> deleted; // Placed items this game flagged as deleted (SetDelete 14636 marks CHANGE_FORM_FLAGS).
    Posted<ItemId> changed;
    std::atomic<std::shared_ptr<TravelGate>> travel;
    std::atomic<std::shared_ptr<ScreenPlayback>> screen;
    std::atomic<std::shared_ptr<QuestInput>> quests;
    Posted<FollowerEvent> followerEvents;
    Posted<std::pair<ActorLife, ActorLife>> followerPresses;
    std::atomic<LootWorld> loot;
    void PrepareLoad();
    void OpenHolder(HolderInput aOpen);
    [[nodiscard]] bool CanTransfer(uint32_t aHandle) const;
    Posted<HolderInput> holders;
    Posted<Lesson> tuition;
    Posted<uint32_t> holderChanges;
    Posted<uint32_t> holderRolls; // The host's rolls of placed containers (PublishRoll).
    std::atomic<bool> readersFinished;
    std::atomic<bool> cellLoaded;
    std::atomic<bool> reviewBag;
    std::atomic<std::shared_ptr<RideInputs>> rides;
    Posted<std::optional<RestChoice>> rest; // no choice means Cancel
    // Load notifications reach this inbox during transfer. Local actions require an installed seat.
    std::atomic<bool> replaced;
    std::atomic<bool> playing;
    [[nodiscard]] bool CanAct() const noexcept override
    {
        return playing && !replaced;
    }

    // Travel playback, death mechanics and the live world continue for a spectator.
    [[nodiscard]] bool CanControl() const noexcept
    {
        return CanAct() && !fallen;
    }
    // A travel can finish the native ride while new player actions are closed.
    [[nodiscard]] std::shared_ptr<RideInputs> RideCallbacks(bool aPress) const
    {
        return (aPress ? CanControl() : !replaced) ? rides.load() : nullptr;
    }
    void PublishLife(const Game& aGame);
    void ScriptMove(const QueuedMove& aMove, bool aParty) override;
    void MoveGuest(const GuestMove& aMove) override
    {
        if (CanAct())
            moves.Post(aMove);
    }
    [[nodiscard]] uint64_t JudgementRevision() const override
    {
        const auto calls = scripts.load();
        return calls ? calls->Revision() : 0;
    }
    // The VM supplies the local player's verified cause, before any deferred native task.
    void CastWeather(const WeatherSpell& aSpell) override
    {
        if (CanAct())
            weather.Post(aSpell);
    }
    void Vote(DialogueVote aVote) override
    {
        if (CanAct())
            votes.Post(aVote);
    }
    void Speech(NpcSpeech aSpeech) override
    {
        if (CanAct())
            speech.Post(std::move(aSpeech));
    }
    void Deliver(Game& aGame, bool aReady);

  private:
    std::atomic<std::shared_ptr<HolderList>> m_list;
    Posted<std::optional<MapPoint>> pins;
    Posted<WeatherSpell> weather;
    Posted<GuestMove> moves;
    Posted<DialogueVote> votes;
    Posted<NpcSpeech> speech;
};
} // namespace Coop

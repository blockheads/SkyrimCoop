#pragma once
#include <core/GameLoop.h>
#include <core/Session.h>
#include <deque>
#include <vector>
#include <utility>
#include <travel/TravelGate.h>
#include <travel/TravelPort.h>

namespace Coop
{
class Travel
{
  public:
    Travel(Session& aSession, TravelPort* apPort) : m_session(aSession), m_port(apPort)
    {
    }

    [[nodiscard]] bool Enabled() const
    {
        return m_port != nullptr;
    }
    [[nodiscard]] std::shared_ptr<TravelGate> Gate() const
    {
        return m_gate;
    }
    void Shutdown(GameLoop, bool aReplaced)
    {
        m_gate->Close(aReplaced ? nullptr : m_port);
    }
    void Gather();
    void Leash(std::optional<bool> aEnabled);
    [[nodiscard]] int LeashSeconds() const;
    void OnNotice(GameLoop, const NotifyMessage& aNotice, uint64_t aNow);
    void BetweenFrames(GameLoop, ActorLife aPlayer, uint64_t aNow);
    [[nodiscard]] std::optional<TravelSignal> TakeDeparture(GameLoop);
    // The trips ordered here and not landed yet, oldest first.
    [[nodiscard]] std::vector<ActionId> Unlanded() const
    {
        std::vector<ActionId> trips;
        if (m_move)
            trips.push_back(m_move->journey.trip);
        for (const auto& move : m_scripted)
            trips.push_back(move.journey.trip);
        return trips;
    }
    // The trip this player just landed, once.
    [[nodiscard]] std::optional<Journey> TakeLanding(GameLoop)
    {
        return std::exchange(m_landed, std::nullopt);
    }

  private:
    void Life(ActorLife aPlayer);
    void Order(const Journey& aTrip);
    void Depart(const TravelGate::Pending& aQueue);
    void Complete(const TravelGate::Pass& aPass, const Destination& aHere);
    void Follow(Landing& aMove, uint64_t aNow);
    void CancelFollow();
    void Signal(const Journey& aTrip, bool aLeader);
    void Send(TravelEvent aEvent, uint64_t aNumber, ActionId aTrip, const Destination& aPlace);

    Session& m_session;
    TravelPort* m_port;
    std::shared_ptr<TravelGate> m_gate{std::make_shared<TravelGate>()};
    ActorLife m_player;
    uint64_t m_now{};
    uint64_t m_number{};
    ActionId m_latest{}, m_lastDeed{};
    std::optional<Journey> m_check;
    std::optional<TravelEvent> m_leash;
    std::optional<Landing> m_move;
    // A later scripted leg can arrive while the previous native load still owns the slot.
    std::deque<Landing> m_scripted;
    std::optional<TravelGate::Pass> m_completed;
    std::optional<TravelSignal> m_departure;
    std::optional<Journey> m_landed;
    std::optional<uint64_t> m_warned;
    bool m_here{};
    bool m_gather{};
};
} // namespace Coop

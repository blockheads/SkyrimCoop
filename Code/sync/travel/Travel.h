#pragma once
#include <core/GameLoop.h>
#include <core/Session.h>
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
    [[nodiscard]] bool Stage(GameLoop, const Destination& aTarget);
    void Gather();
    void Leash(std::optional<bool> aEnabled);
    [[nodiscard]] int LeashSeconds() const;
    void OnNotice(GameLoop, const NotifyMessage& aNotice, uint64_t aNow);
    void BetweenFrames(GameLoop, ActorLife aPlayer, uint64_t aNow);
    [[nodiscard]] std::optional<TravelSignal> TakeDeparture(GameLoop);

  private:
    void Life(ActorLife aPlayer);
    void Order(const Journey& aTrip);
    void Depart(const TravelGate::Pending& aQueue);
    void Complete(const TravelGate::Pass& aPass, const Destination& aHere);
    void Follow(Landing& aMove, uint64_t aNow);
    void CancelFollow();
    void Send(TravelEvent aEvent, uint64_t aNumber, ActionId aTrip, const Destination& aPlace);

    Session& m_session;
    TravelPort* m_port;
    std::shared_ptr<TravelGate> m_gate{std::make_shared<TravelGate>()};
    ActorLife m_player;
    uint64_t m_now{};
    uint64_t m_number{};
    ActionId m_latest{};
    std::optional<Journey> m_check;
    std::optional<TravelEvent> m_leash;
    std::optional<Landing> m_move;
    std::optional<TravelGate::Pass> m_completed;
    std::optional<TravelSignal> m_departure;
    std::optional<uint64_t> m_warned;
    bool m_here{};
    bool m_gather{};
};
} // namespace Coop

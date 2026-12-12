#pragma once
#include <core/GameLoop.h>
#include <core/Posted.h>
#include <core/Session.h>
#include <mounts/MountPort.h>
#include <span>

namespace Coop
{
class Mounts
{
  public:
    Mounts(Session& aSession, ActorLife aLocal, MountPort* apPort)
        : m_session(aSession), m_local(aLocal), m_pPort(apPort)
    {
    }
    void Report(const HorseReport& aHorse);
    [[nodiscard]] const Horse* Current(SubjectId aHorse) const;
    [[nodiscard]] bool Press(ActorLife aHorse);
    // The detach hook captures the interaction before calling the original, then posts it.
    void Detached(const Detach& aEnd);

    void Update(GameLoop);
    void OnNotice(GameLoop, const NotifyMessage& aNotice);
    void BetweenFrames(GameLoop, std::span<const GraphTime> aPlayed);
    void Shutdown(GameLoop);
    [[nodiscard]] std::span<const ActorLife> Retained(GameLoop) const
    {
        return m_retained;
    }
    [[nodiscard]] std::span<const ActorLife> Attached(GameLoop) const
    {
        return m_attached;
    }

  private:
    void OnHorse(const Horse& aHorse);
    void OnDetach(const Detach& aEnd);
    void OnOffer(const Boarding& aOffer);
    void FinishStart();
    void TryOffer();
    void Present(const Seat& aSeat, std::span<const GraphTime> aPlayed);
    void Track(const SeatView& aView, ActionId aAction, const std::optional<Saddle>& aAttempt = {});
    void Release(RideLink& aRecord);
    void Clean();
    [[nodiscard]] bool Blocked(ActorLife aBody) const;
    Session& m_session;
    ActorLife m_local;
    MountPort* m_pPort;
    uint64_t m_number{};
    bool m_pressing{};
    std::optional<RidePress> m_waiting;
    std::optional<RideStart> m_start;
    std::optional<SeatAttempt> m_attempt;
    std::optional<BoardingResult> m_result;
    Posted<Detach> m_ends;
    std::map<SubjectId, Horse> m_horses;
    std::map<SubjectId, RideLink> m_links;
    std::vector<Saddle> m_readers;
    std::vector<ActorLife> m_retained;
    std::vector<ActorLife> m_attached;
};
} // namespace Coop

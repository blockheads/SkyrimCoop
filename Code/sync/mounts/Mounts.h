#pragma once
#include <core/GameLoop.h>
#include <core/Session.h>
#include <mounts/MountPort.h>
#include <mounts/RideInputs.h>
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
    [[nodiscard]] std::shared_ptr<RideInputs> Inputs() const
    {
        return m_inputs;
    }
    [[nodiscard]] std::optional<ActorLife> Driving() const;
    [[nodiscard]] bool RidingAlong() const;
    void FinalSample(GameLoop, const ActorSample& aSample);

    void Update(GameLoop);
    [[nodiscard]] std::span<const ActorSource> Sources(GameLoop, std::span<const ActorSource> aLocal);
    void Publish(GameLoop, std::span<const ActorSource> aSources, uint64_t aNow, bool aHosting);
    void OnNotice(GameLoop, const NotifyMessage& aNotice);
    void BetweenFrames(GameLoop, std::span<const GraphTime> aPlayed);
    void Shutdown(GameLoop, bool aReplaced = false);
    [[nodiscard]] std::span<const ActorLife> Retained(GameLoop) const
    {
        return m_retained;
    }
    [[nodiscard]] std::span<const ActorLife> Attached(GameLoop) const
    {
        return m_attached;
    }

  private:
    void Adopt(const HorseReport& aHorse);
    void PublishInputs();
    void DrainInputs();
    void OnStarted(const RideStart& aStart);
    void OnHorse(const Horse& aHorse);
    void OnDetach(const Detach& aEnd);
    void OnOffer(const Boarding& aOffer);
    void Decline(const Boarding& aOffer);
    void FinishStart();
    void TryInstallSeat(SeatAttempt& aAttempt, SeatView& aSeen);
    void TryOffer();
    void Present(const Seat& aSeat, std::span<const GraphTime> aPlayed);
    void Track(const SeatView& aView, ActionId aAction, const std::optional<Saddle>& aAttempt = {});
    void Release(RideLink& aRecord);
    void CheckLanding();
    void Clean(std::span<const GraphTime> aPlayed);
    [[nodiscard]] bool Blocked(ActorLife aBody) const;
    Session& m_session;
    ActorLife m_local;
    MountPort* m_pPort;
    std::shared_ptr<RideInputs> m_inputs = std::make_shared<RideInputs>();
    uint64_t m_processed{};
    uint64_t m_now{};
    bool m_changed{true};
    bool m_hosting{};
    std::vector<ActorSource> m_sources;
    std::optional<ActorSample> m_last;
    std::optional<RidePress> m_waiting;
    std::optional<RideStart> m_start;
    std::optional<SeatAttempt> m_attempt;
    std::optional<BoardingResult> m_result;
    std::map<SubjectId, Horse> m_horses;
    std::map<SubjectId, RideLink> m_links;
    std::optional<PassengerLanding> m_landing;
    std::vector<Saddle> m_readers;
    std::vector<ActorLife> m_retained;
    std::vector<ActorLife> m_attached;
};
} // namespace Coop

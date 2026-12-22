#pragma once
#include <Values/Travel.h>
#include <copy/CopyTypes.h>
#include <core/GameLoop.h>
#include <core/Session.h>
#include <death/DeathControls.h>
#include <death/DeathPort.h>
#include <memory>
#include <span>

namespace Coop
{
class Deaths
{
  public:
    Deaths(Session& aSession, DeathPort* apPort) : m_session(aSession), m_port(apPort)
    {
    }
    [[nodiscard]] DeathScreen Screen() const
    {
        return {m_fall != FallStage::None, m_shown ? m_watching : PlayerId{}, m_status.stage, m_status.seconds};
    }
    [[nodiscard]] bool Waiting() const
    {
        return m_fall != FallStage::None && m_status.stage == RecoveryStage::Waiting;
    }
    [[nodiscard]] bool Returning() const
    {
        return m_fall == FallStage::Landed || m_fall == FallStage::Returning;
    }
    void Landed(GameLoop, const Journey& aTrip);
    [[nodiscard]] std::shared_ptr<DeathControls> Controls() const
    {
        return m_controls;
    }
    void RestoreDeath(GameLoop, ActorLife aLocal);
    void Cycle(int aDirection);
    void OnNotice(GameLoop, const NotifyMessage& aNotice, const CopyView& aView);
    void AwaitCaster(GameLoop, const CopyView& aView, PlayerId aPlayer, ActorLife aNext);
    [[nodiscard]] std::vector<ActorLife> Retained(GameLoop) const;
    [[nodiscard]] bool Observe(GameLoop, const CopyView& aView);
    void Present(GameLoop, const CopyView& aView, std::span<const ActorLife> aPaired, bool aSceneCamera);
    void Leave(GameLoop, const CopyView& aView);
    void Shutdown(GameLoop, bool aReplaced);

  private:
    void ReturnCasters(const CopyView& aView);
    void Hold();
    void Release(bool aReplaced);
    void ClearWatch(bool aReplaced);
    void Watch(const CopyView& aView, const DeathObservation& aSeen);
    struct Corpse
    {
        ActorLife body;
        std::optional<ActorKey> live;
        uint64_t shown{};
    };
    Session& m_session;
    DeathPort* m_port;
    std::shared_ptr<DeathControls> m_controls{std::make_shared<DeathControls>()};
    std::map<SubjectId, Corpse> m_corpses;
    std::map<PlayerId, ActorKey> m_casters;
    std::vector<ActorKey> m_dismiss;
    bool m_hidden{};
    bool m_started{};
    FallStage m_fall{};
    bool m_held{};
    bool m_restoring{};
    bool m_ragdoll{}; // The revive ran.
    Recovery m_status{{}, RecoveryStage::Counting};
    std::optional<DeathObservation> m_seen;
    PlayerId m_watching{};
    std::optional<ActorKey> m_shown;
    int m_cycle{};
};
} // namespace Coop

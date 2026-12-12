#pragma once
#include <Values/ActorPresentation.h>
#include <atomic>
#include <core/GameLoop.h>
#include <core/PlaybackClock.h>
#include <core/Posted.h>
#include <core/Session.h>
#include <kill_moves/KillMovePort.h>
#include <span>
#include <variant>

namespace Coop
{
class KillMoves
{
  public:
    KillMoves(Session& aSession, ActorLife aLocal, KillMovePort* apPort);
    void Hit(ActorLife aAttacker, uint64_t aSwing);
    [[nodiscard]] bool Protected(ActorLife aVictim) const;
    [[nodiscard]] bool Suppress(const Contact& aContact) const;
    [[nodiscard]] std::optional<ActorLife> Queued(const QueuedKill& aTask);
    void Delivered(KillDelivery aDelivery);
    void Cancelled(CancelKill aJob);
    void Ended(PairEnded aEnd);

    [[nodiscard]] bool Select(GameLoop, const Attack& aAttack, PairSource aSource, const ActorRecord* apAttacker);
    void Update(GameLoop);
    void OnNotice(GameLoop, const NotifyMessage& aNotice);
    void BetweenFrames(GameLoop, const PlaybackClock& aClock);
    [[nodiscard]] std::span<const ActorLife> Paired(GameLoop) const
    {
        return m_paired;
    }
    void Shutdown(GameLoop);

  private:
    struct Run
    {
        Pair pair;
        std::optional<NativeInstance> instance;
        PairObservation before;
        PairPlayback playback{PairPlayback::Waiting};
        bool blowReported{};
    };
    struct Published
    {
        ActorLife local;
        std::vector<ActorLife> protectedActors;
        std::vector<NativeInstance> instances;
        std::set<ActionId> startedHere;
    };
    void Publish();
    void Start(Run& aRun, const PlaybackClock& aClock);
    void Step(const Pair& aPair, PairPhase aPhase, const PairLayout& aLayout = {});
    void Finish(Run& aRun);
    void Restore(Run& aRun, bool aFailed);
    void RevokePermission(const Run& aRun);
    void Process(const PairEnded& aEnd);
    void Process(const QueuedKill& aTask);
    void Process(const KillDelivery& aDelivery);
    void Process(const CancelKill& aCancel);
    void ApplyDeaths();
    Session& m_session;
    ActorLife m_local;
    KillMovePort* m_pPort;
    std::atomic<std::shared_ptr<const Published>> m_published;
    std::map<SubjectId, SwingWindow> m_swings;
    std::map<ActionId, Run> m_runs;
    std::vector<ActorLife> m_paired;
    Posted<std::variant<PairEnded, QueuedKill, KillDelivery, CancelKill>> m_callbacks;
    std::map<TaskId, QueuedKill> m_jobs;
    std::vector<Attack> m_deaths;
    std::vector<Fatality> m_awards;
    std::set<std::pair<SubjectId, LifeId>> m_applied;
};
} // namespace Coop

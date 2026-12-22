#pragma once
#include <WorkerView.h>
#include <core/GameLoop.h>
#include <core/PlaybackClock.h>
#include <core/Session.h>
#include <kill_moves/KillMovePort.h>
#include <kill_moves/PairCallbacks.h>
#include <mutex>
#include <span>

namespace Coop
{
struct ActorFacts;

class KillMoves
{
  public:
    KillMoves(Session& aSession, ActorLife aLocal, KillMovePort* apPort);
    // Pin on the serial thread. Workers use only this handle, even across world teardown.
    [[nodiscard]] std::shared_ptr<PairCallbacks> Callbacks() const
    {
        return m_input;
    }
    [[nodiscard]] bool Settled() const;
    [[nodiscard]] PairTotals Totals() const
    {
        return m_totals;
    }

    void RefreshInput(GameLoop);
    void Update(GameLoop, uint64_t aNow);
    void Capture(GameLoop, uint64_t aNow, std::span<const ActorSource> aSources, const CopyView& aActors);
    void OnNotice(GameLoop, const NotifyMessage& aNotice);
    void BetweenFrames(GameLoop, const PlaybackClock& aClock);
    // Attackers whose own game started the pair: only there does the clip slide them to their mark.
    [[nodiscard]] std::span<const ActorLife> Sliding(GameLoop) const
    {
        return m_sliding;
    }
    [[nodiscard]] std::span<const ActorLife> Paired(GameLoop) const
    {
        return m_paired;
    }
    void Shutdown(GameLoop, bool aReplaced);

  private:
    friend class HostPairs;
    [[nodiscard]] bool Eligible(const ActorFacts& aActor) const;
    void Hold(const Pair& aPair);
    void Withdraw(ActionId aPair);

    struct Run
    {
        Pair pair;
        std::optional<NativeInstance> instance;
        PairObservation before;
        PairPlayback playback{PairPlayback::Waiting};
        bool blowReported{};
        bool blowLanded{};
        bool ended{};
        bool releasing{};
        bool awaitingNotice{};
    };
    struct Inbox final : PairCallbacks
    {
        WorkerView<PairView> view;
        mutable std::mutex lock;
        std::vector<PairReport> pending;

        [[nodiscard]] std::shared_ptr<const PairView> Read() const override
        {
            return view.Read();
        }
        [[nodiscard]] const PairView* Published() const override
        {
            return view.Published();
        }
        void Detach() override
        {
            view.Detach();
        }
        bool Post(PairReport aReport) override;
        [[nodiscard]] std::vector<PairReport> Drain();
        [[nodiscard]] bool Empty() const;
    };
    [[nodiscard]] std::shared_ptr<const PairView> Snapshot(const PairAction* apStarting = nullptr) const;
    void Publish(const PairAction* apStarting = nullptr);
    void Process(const SelectedSwing& aPick);
    void Process(const OrdinaryHit& aHit);
    void Start(Run& aRun, const PlaybackClock& aClock);
    void Step(const Pair& aPair, PairPhase aPhase, const PairLayout& aLayout = {});
    void Finish(Run& aRun);
    void Release(Run& aRun);
    void Restore(Run& aRun, bool aFailed);
    void RevokePermission(const Run& aRun);
    void Process(const PairEnded& aEnd);
    void Process(const QueuedKill& aTask);
    void Process(const KillDelivery& aDelivery);
    void Process(const CancelKill& aCancel);
    struct PendingDeath
    {
        ActorLife attacker;
        ActorLife victim;
        bool submitted{};
    };
    // Whether the victim is dead in this game.
    [[nodiscard]] bool ApplyDeath(PendingDeath& aDeath);
    void ApplyDeaths(std::optional<ActorLife> aOnly);
    Session& m_session;
    ActorLife m_local;
    KillMovePort* m_pPort;
    std::shared_ptr<Inbox> m_input{std::make_shared<Inbox>()};
    PairTotals m_totals;
    uint64_t m_now{};
    std::map<SubjectId, SwingWindow> m_swings;
    std::map<ActionId, Run> m_runs;
    std::vector<ActorLife> m_paired;
    std::vector<ActorLife> m_sliding;
    std::map<TaskId, QueuedKill> m_jobs;
    std::vector<PendingDeath> m_deaths;
    std::vector<Fatality> m_awards;
    std::set<std::pair<SubjectId, LifeId>> m_applied;
};
} // namespace Coop

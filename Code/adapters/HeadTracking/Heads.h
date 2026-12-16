#pragma once
#include <adapters/Combat/Fighting.h>
#include <head_tracking/TrackingPort.h>

namespace Coop::Native
{
class Heads final : public TrackingPort
{
  public:
    Heads(const Fighting& aCombat, bool (*aCanAct)()) : m_combat(aCombat), m_canAct(aCanAct)
    {
    }
    [[nodiscard]] std::optional<HeadObservation> Observe(const ActorSource& aSource, ActorLife aProjected) const override;
    Gaze Pick(const ActorSource& aSource, GlanceStep aStep, ActorLife aHeld) override;
    void Publish(const TrackingCallbacks& aInput, WorldId aWorld, const Looks& aLooks) override;
    void Clear(const TrackingCallbacks& aInput) override;
    void DetachJobs();

    void Process(Actor* apActor, float aDelta, NiAVObject* apObject, Engine::SignatureOf<38009>* apReal) const;
    void Ambient(Actor* apActor, TESObjectREFR*& apTarget, Engine::SignatureOf<38012>* apReal) const;
    void Selected(uint32_t aHandle) const;
    CrimeEngine::DetectionState* Detection(Actor* apActor, uint32_t aHandle, Actor* apLocal,
                                            Engine::SignatureOf<37758>* apReal) const;
    bool Path(Actor* apActor, NiPoint3* apPoint) const;
    bool Controller(AIProcess* apProcess) const;

  private:
    struct View
    {
        std::shared_ptr<const Fighting::View> actors;
        Looks looks;
        std::map<uint32_t, ActorLife> players;
        std::map<SubjectId, std::shared_ptr<std::atomic<uint32_t>>> selected;
    };
    using Snapshot = WorkerView<View>::Snapshot;
    [[nodiscard]] Snapshot Active() const;
    [[nodiscard]] static ActorLife Nearest(const View& aView, Actor* apActor, ActorLife aHeld);
    static void Install(const View& aView, Actor* apActor, const Gaze& aLook);

    const Fighting& m_combat;
    bool (*m_canAct)();
    const TrackingCallbacks* m_input{};
    WorkerView<View> m_jobs;
    std::atomic<bool> m_active;
};
} // namespace Coop::Native

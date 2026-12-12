#pragma once
#include <adapters/Combat/Fighting.h>
#include <stealth/StealthPort.h>

namespace Coop::Native
{
class Senses final : public StealthPort
{
  public:
    Senses(const Fighting& aCombat, bool (*aCanAct)()) : m_combat(aCombat), m_canAct(aCanAct)
    {
    }
    std::optional<Exposure> Read(ActorLife aPlayer) const override;
    bool Changed() override
    {
        return m_dirty.exchange(false, std::memory_order_relaxed);
    }
    std::optional<Detection> Inspect(ActorLife aTarget) const override;
    void Publish(const StealthCallbacks& aInput, ActorLife aLocal, bool aGuest,
                 const std::optional<EyeReading>& aEye, const Exposures& aPlayers) override;
    void Clear(const StealthCallbacks& aInput) override;
    void DetachJobs();

    void Pass(ActorKnowledge* apKnowledge, CrimeEngine::DetectionState* apState) const;
    bool Noise(Actor* apActor) const;
    bool Highest(Actor* apActor, int32_t& aLevel, uint32_t& aSeeing) const;
    bool Lowest(Actor* apActor, float& aStealth) const;
    bool Player(TESObjectREFR* apActor) const;
    bool Light(void* apProcess, float& aLight) const;
    bool Skill(ActorValueOwner* apOwner, float& aSkill) const;
    bool Combat(Actor* apVictim, Actor* apStriker, bool& aValue) const;
    bool DetectionLevel(Actor* apVictim, Actor* apStriker, int32_t& aLevel) const;

  private:
    struct View
    {
        std::shared_ptr<const Fighting::View> actors;
        ActorLife local;
        bool guest{};
        std::optional<EyeReading> eye;
        Exposures exposure;
        std::set<uint32_t> players;
        uint32_t here{};
        std::map<const void*, ActorLife> light;
        std::map<const ActorValueOwner*, float> skill;
    };
    using Snapshot = WorkerView<View>::Snapshot;
    [[nodiscard]] Snapshot Active() const;
    const Fighting& m_combat;
    bool (*m_canAct)();
    const StealthCallbacks* m_input{};
    WorkerView<View> m_jobs;
    std::atomic<bool> m_active{};
    mutable std::atomic<bool> m_dirty{};
    mutable bool m_rebind{}; // Inspect and Publish run between frames.
};
} // namespace Coop::Native

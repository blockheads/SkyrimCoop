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
    bool Changed(ActorLife aPlayer) override;
    std::optional<Detection> Inspect(ActorLife aTarget) const override;
    void Publish(const StealthCallbacks& aInput, ActorLife aLocal, bool aGuest,
                 const std::optional<EyeReading>& aEye, const Exposures& aPlayers) override;
    void Clear(const StealthCallbacks& aInput) override;
    void DetachJobs();

    void Pass(ActorKnowledge* apKnowledge, CrimeEngine::DetectionState* apState) const;
    bool Noise(TESObjectREFR* apActor) const;
    bool Highest(Actor* apActor, int32_t& aLevel, uint32_t& aSeeing) const;
    bool Lowest(Actor* apActor, float& aStealth) const;
    bool Player(TESObjectREFR* apActor, bool aNative = false) const;
    bool Light(void* apProcess, float& aLight) const;
    bool Skill(ActorValueOwner* apOwner, float& aSkill) const;
    bool Combat(Actor* apVictim, Actor* apStriker, bool& aValue) const;
    bool DetectionLevel(Actor* apVictim, Actor* apStriker, int32_t& aLevel) const;

  private:
    struct Watch
    {
        explicit Watch(ActorLife aBody) : body(aBody)
        {
        }
        ActorLife body;
        std::atomic<bool> dirty{true};
    };
    struct View
    {
        std::shared_ptr<const Fighting::View> actors;
        ActorLife local;
        bool guest{};
        std::optional<EyeReading> eye;
        Exposures exposure;
        std::map<uint32_t, std::shared_ptr<Watch>> players;
        uint32_t here{};
        std::map<const void*, ActorLife> light;
        std::set<const ActorValueOwner*> trained;
    };
    using Snapshot = WorkerView<View>::Snapshot;
    [[nodiscard]] Snapshot Active() const;
    const Fighting& m_combat;
    bool (*m_canAct)();
    const StealthCallbacks* m_input{};
    WorkerView<View> m_jobs;
    std::atomic<bool> m_active;
    mutable bool m_rebind{}; // Inspect and Publish run between frames.
};
} // namespace Coop::Native

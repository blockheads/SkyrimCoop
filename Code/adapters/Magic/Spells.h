#pragma once
#include <Functions/Forms.h>
#include <adapters/Combat/Fighting.h>
#include <magic/MagicPort.h>
#include <set>

namespace Coop::Native
{
class Spells final : public MagicPort
{
  public:
    Spells(Fighting& aCombat, ActorCopies& aCopies, bool (*aCanAct)())
        : m_combat(aCombat), m_copies(aCopies), m_canAct(aCanAct)
    {
    }
    void Publish(std::shared_ptr<MagicCallbacks>, WorldId, bool, std::shared_ptr<const SpellBook>) override;
    void Clear(const MagicCallbacks&, bool) override;
    void DetachJobs(bool aReplaced = true);
    std::optional<AuraState> Observe(ActorLife) const override;
    std::vector<uint32_t> BaseSpells() const override;
    bool Trained(ActorLife) const override;
    std::optional<uint32_t> Train(ActorLife, const PlayerTraining&, TrainingChanges) override;
    SpellResult Cast(const HandCast&) override;
    bool Casting(const HandCast&) const override;
    void Stop(const HandCast&) override;
    SpellResult Launch(const SpellFlight&) override;
    SpellResult Apply(const SpellLanding&) override;
    void Practice(const HealUse& aUse) override;
    SpellResult Flash(const EffectBurst&) override;
    bool Present(const AuraState&, std::span<const uint32_t>) override;

    void Skill(ValueModifierEffect* apEffect, float aSeconds, float aScale) const;
    void Free(ActorMagicCaster*) const;
    bool Start(ActorMagicCaster*, MagicItem*) const;
    void Interrupt(ActorMagicCaster*) const;
    bool Guest() const;
    bool Add(MagicTarget*, MagicTarget::AddTargetData&, Engine::SignatureOf<34526>*) const;
    bool HitSpell(Actor*, SpellItem*, Actor*) const;
    bool CopyPerks(const Actor*) const;
    void Evaluate(ActiveEffect*, float, bool, Engine::SignatureOf<34062>*) const;
    // A magic effect's own conditions are being read. CasterCondition answers them: none, the engine reads it unchanged.
    static bool Evaluating();
    static std::optional<bool> CasterCondition(const TESConditionItem*, ConditionCheckParams&,
                                               Engine::SignatureOf<29924>*);
    void Visual(ActiveEffect*, bool, bool) const;
    std::optional<bool> Has(MagicTarget*, MagicItem*, EffectSetting*, BGSKeyword*, MagicItem**) const;
    BSPointerHandle<Projectile>* Fire(BSPointerHandle<Projectile>*, Projectile::LaunchData&, bool,
                                      Engine::SignatureOf<44108>*) const;

  private:
    struct View
    {
        std::shared_ptr<MagicCallbacks> input;
        WorkerView<Fighting::View>::Snapshot actors;
        std::shared_ptr<const SpellBook> copies;
        bool guest{};
    };
    using Snapshot = WorkerView<View>::Snapshot;
    [[nodiscard]] Snapshot Read() const;
    [[nodiscard]] SpellSide Side(const View&, const Actor*) const;
    static bool Personal(const EffectSetting*);
    static bool Channel(MagicItem*);
    static CastingStep CastStep(MagicItem&);
    Fighting& m_combat;
    ActorCopies& m_copies;
    bool (*m_canAct)();
    WorkerView<View> m_jobs;
    std::atomic<bool> m_active;
    std::shared_ptr<MagicCallbacks> m_input;
    std::atomic<bool> m_forgetEnchantments;
    std::set<uint32_t> m_enchantments;
};
} // namespace Coop::Native

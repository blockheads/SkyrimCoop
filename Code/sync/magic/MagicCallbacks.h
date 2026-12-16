#pragma once
#include <atomic>
#include <combat/CombatTypes.h>
#include <magic/MagicTypes.h>

namespace Coop
{
struct MagicCallbacks
{
    virtual ~MagicCallbacks() = default;
    void Unsupported()
    {
        m_unsupported.fetch_add(1, std::memory_order_relaxed);
    }
    [[nodiscard]] uint64_t UnsupportedCount() const
    {
        return m_unsupported.load(std::memory_order_relaxed);
    }
    virtual void Post(MagicEvent aEvent) = 0;
    virtual void Changed(ActorLife aBody) = 0;
    static bool CanInfluence(SpellSide aFrom, SpellSide aTo, ControlEffect aControl);
    static SpellLandingStep Landing(const LandingFacts& aFacts);
    static CastingStep Casting(const CastFacts& aCast, std::span<const std::optional<PrivacyFacts>> aEffects = {});
    static ShotStep Shot(SpellSide aSide, bool aChannel, bool aGuest, bool aRemote, bool aScripted = false);
    static bool CanLaunch(const SpellFlight& aShot, bool aChannel, bool aExplodes);
    static bool Flash(bool aHasArt, bool aNoHit, bool aPersist, float aDuration, bool aFireAndForget);
    [[nodiscard]] static bool Personal(const PrivacyFacts& aEffect);
    [[nodiscard]] static bool PublishesFlash(bool aStarts, bool aFlash, bool aPersonal, CombatSide aBody);
    [[nodiscard]] static bool ReadsSpellBook(SpellSide aBody);
    [[nodiscard]] static HeldAnswer Held(const AuraState* apState, ActorLife aBody, const EffectQuery& aQuery);
    [[nodiscard]] static bool ClearsTraining(const AuraState& aState, SpellSide aBody);
    [[nodiscard]] static bool SkipsCastCheck(ActorMode aMode);
    [[nodiscard]] static bool MayStartCast(ActorMode aMode);
    [[nodiscard]] static bool ReportsInterrupt(SpellSide aCaster);
    [[nodiscard]] static bool BlocksSummon(std::optional<bool> aGuest);
    [[nodiscard]] static SpellSide Author(SpellSide aCaster, bool aHitSpell, bool aSelf);
    [[nodiscard]] static bool LandsHere(SpellLandingStep aStep);
    [[nodiscard]] static LandingCheck Check(const LandingTarget& aTarget);
    [[nodiscard]] static SpellResult Landed(bool aCaster, bool aSelf, int32_t aHostileEffects);
    [[nodiscard]] static std::optional<float> HealShare(const HealFacts& aFacts);
    [[nodiscard]] static std::optional<float> PracticeAward(const PracticeFacts& aFacts);

  private:
    std::atomic<uint64_t> m_unsupported;
};
} // namespace Coop

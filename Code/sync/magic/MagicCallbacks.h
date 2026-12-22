#pragma once
#include <atomic>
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
    static bool MayLand(const LandingFacts& aFacts, bool aCrafted);
    static CastingStep Casting(const CastFacts& aCast);
    static ShotStep Shot(SpellSide aSide, bool aChannel, bool aGuest, bool aRemote, bool aScripted = false);
    static bool CanLaunch(const SpellFlight& aShot, bool aChannel, bool aExplodes);
    [[nodiscard]] static bool SpellTarget(const AuraState& aState, uint32_t aSpell);
    static bool Flash(bool aHasArt, bool aNoHit, bool aPersist, float aDuration, bool aFireAndForget);

  private:
    std::atomic<uint64_t> m_unsupported;
};
} // namespace Coop

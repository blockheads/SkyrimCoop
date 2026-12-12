#pragma once
#include <core/Session.h>
#include <deque>
#include <magic/MagicTypes.h>
#include <party/ActivityTypes.h>

namespace Coop
{
class HostMagic
{
  public:
    explicit HostMagic(Session& aSession) : m_out(aSession), m_host(aSession.Local())
    {
    }
    void Cast(PlayerId aFrom, const HandCast& aCast, const ActorFacts& aCaster, const ActorFacts& aTarget);
    void Launch(PlayerId aFrom, const SpellFlight& aShot, const ActorFacts& aSource);
    void Land(PlayerId aFrom, const SpellLanding& aEffect, const ActorFacts& aSource, const ActorFacts& aTarget,
              ActionId aRide, ActionId aOther, uint64_t aNow);
    void Heal(PlayerId aFrom, const HealUse& aUse, const ActorFacts& aCaster, const ActorFacts& aTarget,
              uint64_t aNow);
    void Effects(PlayerId aFrom, AuraState aState, const ActorFacts& aBody, const ActorFacts& aLeader);
    void Flash(PlayerId aFrom, const EffectBurst& aFlash, const ActorFacts& aBody);
    void Gone(ActorLife aBody);
    void Stop(ActorLife aCaster);
    void WriteSnapshot(PlayerId aTo);
    [[nodiscard]] uint64_t SkippedPerks() const
    {
        return m_skippedPerks;
    }
    [[nodiscard]] uint64_t Rejected() const
    {
        return m_rejected;
    }

  private:
    struct Landing
    {
        ActorLife caster, target;
        uint32_t spell{}, effect{};
        uint16_t entry{};
        uint64_t until{};
    };
    std::deque<Landing> m_landings;
    std::map<SubjectId, uint64_t> m_lastHeal;
    HostOutput m_out;
    PlayerId m_host;
    std::map<SpellHand, HandCast> m_channels;
    SpellBook m_effects;
    uint64_t m_rejected{}, m_skippedPerks{};
};
} // namespace Coop

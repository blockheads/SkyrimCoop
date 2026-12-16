#pragma once
#include <deque>
#include <magic/MagicTypes.h>
#include <party/ActivityTypes.h>

namespace Coop
{
// The host's list of sustained casts.
enum class CastRoute : uint8_t
{
    Ignore,
    Stop,
    Hold,
    Once,
    ReplaceOnce // The hand's running channel ends before the new cast.
};
[[nodiscard]] CastRoute RouteCast(const HandCast* apCurrent, const HandCast& aCast);
[[nodiscard]] bool EndsChannel(const HandCast& aCast, ActorLife aDead);
// A raised actor can die again before the next active effect scan.
[[nodiscard]] std::optional<AuraState> EndRaised(const AuraState* apState, ActorLife aDead);

// One possible Restoration award per approved effect, without retaining the spell recipe.
struct HealCredit
{
    ActorLife caster, target;
    uint32_t spell{}, effect{};
    uint16_t entry{};
    uint64_t until{};
};
[[nodiscard]] std::optional<HealCredit> OpenHealCredit(const SpellLanding& aEffect, const ActorFacts& aTarget,
                                                       uint64_t aNow);
[[nodiscard]] bool DropsOldest(const std::deque<HealCredit>& aCredits, uint64_t aNow);
[[nodiscard]] std::optional<size_t> MatchHealCredit(const std::deque<HealCredit>& aCredits, const HealUse& aUse,
                                                    uint64_t aNow);
[[nodiscard]] bool LosesCredit(const HealCredit& aCredit, ActorLife aDead);
[[nodiscard]] PlayerId LandingRecipient(PlayerId aHost, const SpellLanding& aEffect, const ActorFacts& aTarget);

// Another game's cast.
[[nodiscard]] bool ShownElsewhere(const CopyView& aView, ActorLife aBody);
[[nodiscard]] CastRoute ReceiveCast(const CopyView& aView, const HandCast& aCast, const HandCast* apChannel);
[[nodiscard]] bool ChannelDue(const Representation* apCaster, const std::optional<ActorKey>& aShown, uint64_t aCheck,
                              uint64_t aNow);
[[nodiscard]] uint64_t NextChannelCheck(SpellResult aResult, uint64_t aNow);
} // namespace Coop

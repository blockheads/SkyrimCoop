#pragma once
#include <combat/CombatTypes.h>
#include <copy/CopyTypes.h>
#include <party/ActivityTypes.h>

namespace Coop
{
using Fights = std::map<SubjectId, Fight>;
[[nodiscard]] const ActorRecord* LivingCombatant(const CopyView& aView, ActorLife aBody);
[[nodiscard]] bool FightingNow(const CopyView& aView, const Fights& aFights, PlayerId aPlayer);
[[nodiscard]] Fight CopyFight(const CopyView& aView, const Fights& aFights, const ActorRecord& aRecord);
[[nodiscard]] bool AcceptFight(PlayerId aSender, const Fight& aFight, const ActorFacts& aActor);
[[nodiscard]] GroupStep MatchGroup(uint64_t aWanted, uint64_t aHeld, bool aController, bool aShared, bool aTarget,
                                   bool aActive);
} // namespace Coop

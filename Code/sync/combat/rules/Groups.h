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
// What the host publishes, without enemies that died, changed life or belong to the party.
[[nodiscard]] std::optional<Fight> ResolveFight(PlayerId aSender, const Fight& aFight, const ActorFacts& aActor,
                                                std::span<const ActorFacts> aEnemies);
[[nodiscard]] bool InFight(const Fights& aFights, ActorLife aPlayer);
[[nodiscard]] bool SamplesFight(const ActorRecord& aRecord, PlayerId aHere);
[[nodiscard]] bool ReportsFight(const Fight* apSeen, const Fight& aFight);

// Skyrim's combat calls on a copy.
[[nodiscard]] bool BlockCombat(ActorMode aMode, bool aPresenting);
[[nodiscard]] bool HoldGroup(size_t aMembers, size_t aCopies);
[[nodiscard]] CombatStep DecideCombatUpdate(ActorMode aMode, bool aSearches);
[[nodiscard]] bool RestoreStopped(CombatSide aSide);
[[nodiscard]] AttackQuery JudgeAttack(CombatSide aOther, uint8_t aFlags, bool aPresenting, bool aProvoked);

// Showing the owner's fight on a copy.
struct FightDisplay
{
    ActorKey binding;
    uint64_t until{};
    bool dead{};
    bool ready{};
};
struct DisplayPlan
{
    uint64_t until{};
    bool present{};
    bool expired{};
};
using FightGroups = std::set<std::pair<PlayerId, uint32_t>>;
[[nodiscard]] bool ShowsFight(const Representation& aRow, PlayerId aHere);
[[nodiscard]] bool DisplayChanged(const FightDisplay& aShown, const Representation& aRow);
[[nodiscard]] bool RefreshFight(const ActorRecord& aRecord, const Fight* apFight, const std::set<SubjectId>& aChanged,
                                const FightGroups& aGroups);
[[nodiscard]] DisplayPlan PlanDisplay(uint64_t aUntil, bool aRefresh, uint64_t aNow);
[[nodiscard]] ActorLife OpeningTarget(const Fight& aFight, std::span<const ActorLife> aPresent);
[[nodiscard]] ActorLife GroupToJoin(SubjectId aActor, uint64_t aWanted, std::span<const GroupHolder> aHolders);
[[nodiscard]] GroupStep MatchGroup(uint64_t aWanted, uint64_t aHeld, bool aController, bool aShared, bool aTarget,
                                   bool aActive);
[[nodiscard]] GroupWork AfterGroup(bool aGroup);
} // namespace Coop

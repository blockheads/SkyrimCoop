#pragma once
#include <quests/QuestTypes.h>
#include <span>

namespace Coop
{
enum class StageAction : uint8_t
{
    Vanilla,
    Observe,
    Withhold
};
[[nodiscard]] StageAction DecideStage(bool aHost, bool aShared, bool aReplay);

enum class JournalCopy : uint8_t
{
    None,
    State,
    WithLog
};
[[nodiscard]] JournalCopy CatchUp(const QuestRecord& aQuest, uint64_t aChanged, uint64_t aSaved);

// A live quest can start, write its journal and stop between two samples.
[[nodiscard]] JournalStart BeginJournal(uint16_t aBefore, uint16_t aAfter, bool aLiveEntry);
[[nodiscard]] bool ValidQuest(const QuestRecord& aRecord);
[[nodiscard]] bool ValidJournal(const JournalPage& aPage);
[[nodiscard]] uint8_t ObjectiveIn(const QuestRecord& aRecord, uint16_t aIndex);
// The player's list holds an entry for each objective and start, so a repeated job is listed again in the same state.
[[nodiscard]] ObjectiveStep StepObjective(const QuestRecord& aRecord, uint16_t aIndex, uint8_t aHere, bool aSnapshot,
                                          bool aNewStart);
[[nodiscard]] std::vector<JournalNotice> MissingEntries(std::span<const JournalNotice> aHere,
                                                         std::span<const JournalNotice> aHistory);
// A form made in this game means nothing in another.
[[nodiscard]] QuestText ShareText(QuestText aText);
[[nodiscard]] QuestRole NameRole(QuestRole aRole, ActorLife aActor, ObjectId aObject);
// A role shown on a reference for the first time. An actor's alias runs its AI, which stays with the host.
[[nodiscard]] bool NewlyFilled(const QuestRole& aRole, const RoleAddress& aHere, const RoleAddress* apShown);
// Conditional/closest-match alias fills (25160) skip the local player (g_thePlayer).
// A guest player's copy represents a player, never an NPC fill candidate.
[[nodiscard]] bool AliasFillCandidate(bool aLocalPlayer, bool aPlayerCopy) noexcept;

[[nodiscard]] FinishNotice FinishJournal(uint16_t aNow, uint16_t aAfter, bool aSnapshot);
} // namespace Coop

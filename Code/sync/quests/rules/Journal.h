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
// Zero means the arrival has no known native save boundary.
[[nodiscard]] JournalCopy CatchUp(const QuestRecord& aQuest, uint64_t aChanged, uint64_t aSaved);

// A live quest can start, write its journal and stop between two samples.
[[nodiscard]] JournalStart BeginJournal(uint16_t aBefore, uint16_t aAfter, bool aLiveEntry);
[[nodiscard]] bool ValidQuest(const QuestRecord& aRecord);
[[nodiscard]] bool ValidJournal(const JournalPage& aPage);
[[nodiscard]] uint8_t ObjectiveIn(const QuestRecord& aRecord, uint16_t aIndex);
[[nodiscard]] std::vector<JournalNotice> MissingEntries(std::span<const JournalNotice> aHere,
                                                         std::span<const JournalNotice> aHistory);
[[nodiscard]] QuestRole NameRole(QuestRole aRole, ActorLife aActor, ObjectId aObject);

[[nodiscard]] FinishNotice FinishJournal(uint16_t aNow, uint16_t aAfter, bool aSnapshot);
} // namespace Coop

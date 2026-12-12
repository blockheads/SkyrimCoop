#pragma once
#include <Values/Quests.h>

namespace Coop
{
inline constexpr uint16_t kQuestRunning = 1, kQuestComplete = 2, kQuestFailed = 0x40, kQuestStarting = 0x80;
inline constexpr uint16_t kQuestStarted = kQuestRunning | kQuestStarting;
inline constexpr uint16_t kStoryFlags = kQuestStarted | kQuestComplete | kQuestFailed;

struct JournalStart
{
    uint16_t flags{};
    bool dialogue{};
};

// A live quest can start, write its journal and stop between two samples.
[[nodiscard]] JournalStart BeginJournal(uint16_t aBefore, uint16_t aAfter, bool aLiveEntry);
[[nodiscard]] bool ValidQuest(const QuestRecord& aRecord);
[[nodiscard]] bool ValidJournal(const JournalPage& aPage);
[[nodiscard]] uint8_t ObjectiveIn(const QuestRecord& aRecord, uint16_t aIndex);
[[nodiscard]] QuestRole NameRole(QuestRole aRole, ActorLife aActor, ObjectId aObject);

enum class FinishNotice : uint8_t
{
    None,
    Complete,
    Fail
};
[[nodiscard]] FinishNotice FinishJournal(uint16_t aNow, uint16_t aAfter, bool aSnapshot);
} // namespace Coop

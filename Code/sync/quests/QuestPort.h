#pragma once
#include <quests/QuestTypes.h>

namespace Coop
{
struct QuestPort
{
    virtual ~QuestPort() = default;
    [[nodiscard]] virtual std::vector<uint32_t> Quests() = 0;
    [[nodiscard]] virtual std::optional<QuestRecord> Read(uint32_t aQuest) = 0;
    [[nodiscard]] virtual std::optional<uint16_t> Flags(uint32_t aQuest) = 0;
    virtual void Open(uint32_t aQuest, JournalStart aStart) = 0;
    // The start's words, before anything shows them. True when this is another start than the one current here.
    virtual bool Word(uint32_t aQuest, const QuestText& aText) = 0;
    [[nodiscard]] virtual std::optional<LocatedRole> Locate(uint32_t aQuest, const RoleTarget& aRole) = 0;
    virtual void Release(uint32_t aQuest, uint32_t aHandle) = 0;
    // Give a lying item the alias its displayed role names, so a pickup finds the quest's own list.
    virtual void Bind(uint32_t aQuest, uint32_t aSlot, uint32_t aHandle) = 0;
    [[nodiscard]] virtual std::vector<JournalNotice> History() = 0;
    virtual void Append(const JournalNotice& aEntry) = 0;
    virtual void Notice(const JournalNotice& aEntry) = 0;
    virtual void Restore(const QuestRecord& aQuest, FinishNotice aNotice, bool aSnapshot, bool aNewStart) = 0;

    [[nodiscard]] virtual StoryReference Identify(uint32_t aHandle) = 0;
    [[nodiscard]] virtual uint32_t PlayerHandle() = 0;
    [[nodiscard]] virtual std::optional<StorySchema> Schema(uint32_t aType) = 0;
    [[nodiscard]] virtual std::optional<uint32_t> Raise(const StoryDeed& aDeed, const ActorKey& aPlayer) = 0;
};
} // namespace Coop

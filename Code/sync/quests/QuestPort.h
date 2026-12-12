#pragma once
#include <core/ActorTypes.h>
#include <optional>
#include <quests/rules/Journal.h>
#include <quests/rules/Story.h>

namespace Coop
{
struct RoleTarget
{
    QuestRole role;
    std::optional<ActorKey> copy;
    uint32_t form{}, handle{}; // Local address of a shared object.
};

struct QuestPort
{
    virtual ~QuestPort() = default;
    [[nodiscard]] virtual std::vector<uint32_t> Quests() = 0;
    [[nodiscard]] virtual std::optional<QuestRecord> Read(uint32_t aQuest) = 0;
    [[nodiscard]] virtual std::optional<uint16_t> Flags(uint32_t aQuest) = 0;
    virtual void Open(uint32_t aQuest, JournalStart aStart) = 0;
    [[nodiscard]] virtual bool Fill(uint32_t aQuest, const RoleTarget& aRole) = 0;
    virtual void ClearRoles(uint32_t aQuest) = 0;
    virtual void Notice(const JournalNotice& aEntry) = 0;
    virtual void Restore(const QuestRecord& aQuest, FinishNotice aNotice, bool aSnapshot) = 0;

    [[nodiscard]] virtual StoryReference Identify(uint32_t aHandle) = 0;
    [[nodiscard]] virtual uint32_t PlayerHandle() = 0;
    [[nodiscard]] virtual std::optional<StorySchema> Schema(uint32_t aType) = 0;
    [[nodiscard]] virtual std::optional<uint32_t> Raise(const StoryDeed& aDeed, const ActorKey& aPlayer) = 0;
};
} // namespace Coop

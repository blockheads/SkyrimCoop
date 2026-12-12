#pragma once
#include <algorithm>
#include <map>
#include <quests/QuestPort.h>
#include <set>

namespace Coop::Tests
{
struct FakeQuests final : QuestPort
{
    std::map<uint32_t, QuestRecord> records;
    std::map<uint32_t, uint16_t> privateFlags;
    std::set<uint32_t> unavailable;
    std::vector<JournalNotice> log, notices;
    std::vector<std::pair<uint32_t, FinishNotice>> status;
    std::vector<uint32_t> dialogue;
    std::vector<std::pair<StoryDeed, ActorKey>> raised;
    std::map<uint32_t, StorySchema> schemas;
    std::map<uint32_t, StoryReference> handles;
    std::map<uint32_t, int> reads;
    std::vector<RoleTarget> roles;
    bool itemFails{};
    int restores{}, opened{}, inspected{};

    std::vector<uint32_t> Quests() override
    {
        std::vector<uint32_t> result;
        for (const auto& [id, record] : records)
            result.push_back(id);
        return result;
    }
    std::optional<QuestRecord> Read(uint32_t aForm) override
    {
        ++reads[aForm];
        if (!records.contains(aForm))
            return {};
        return records.at(aForm);
    }
    std::optional<uint16_t> Flags(uint32_t aForm) override
    {
        if (!records.contains(aForm))
            return {};
        return static_cast<uint16_t>(records.at(aForm).flags | privateFlags[aForm]);
    }
    void Open(uint32_t aForm, JournalStart aStart) override
    {
        ++opened;
        if (aStart.dialogue)
            dialogue.push_back(aForm);
        auto& flags = records.at(aForm).flags;
        flags = static_cast<uint16_t>((flags & ~kQuestStarted) | aStart.flags);
    }
    bool Fill(uint32_t aForm, const RoleTarget& aRole) override
    {
        if (unavailable.contains(aRole.form))
            return false;
        auto& current = records.at(aForm).roles;
        auto row = aRole.role;
        if (aRole.copy)
            row.target = {aRole.copy->form};
        else
            row.target = {aRole.form};
        auto previous = std::ranges::find(current, row.slot, &QuestRole::slot);
        if (previous != current.end() && *previous == row)
            return true;
        roles.push_back(aRole);
        if (previous == current.end())
            current.push_back(row);
        else
            *previous = row;
        return true;
    }
    void ClearRoles(uint32_t aForm) override
    {
        records.at(aForm).roles.clear();
    }
    std::vector<JournalNotice> History() override
    {
        return log;
    }
    void Append(const JournalNotice& aEntry) override
    {
        log.push_back(aEntry);
    }
    void Notice(const JournalNotice& aEntry) override
    {
        notices.push_back(aEntry);
        if (!aEntry.objective)
        {
            log.push_back(aEntry);
            if (itemFails)
                records.at(aEntry.quest).flags |= kQuestComplete | kQuestFailed;
        }
    }
    void Restore(const QuestRecord& aRecord, FinishNotice aNotice, bool) override
    {
        ++restores;
        auto& current = records.at(aRecord.form);
        current.done = aRecord.done;
        current.flags = aRecord.flags;
        current.objectives = aRecord.objectives;
        current.stage = aRecord.stage;
        if (aNotice != FinishNotice::None)
            status.emplace_back(aRecord.form, aNotice);
    }
    uint32_t PlayerHandle() override
    {
        return 114;
    }
    StoryReference Identify(uint32_t aHandle) override
    {
        ++inspected;
        return handles[aHandle];
    }
    std::optional<StorySchema> Schema(uint32_t aType) override
    {
        if (schemas.contains(aType))
            return schemas.at(aType);
        return {};
    }
    std::optional<uint32_t> Raise(const StoryDeed& aEvent, const ActorKey& aPlayer) override
    {
        raised.emplace_back(aEvent, aPlayer);
        return static_cast<uint32_t>(raised.size());
    }
};
} // namespace Coop::Tests

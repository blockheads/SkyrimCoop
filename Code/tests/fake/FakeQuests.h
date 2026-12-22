#pragma once
#include <algorithm>
#include <common/AliasArrayWalks.h>
#include <functional>
#include <map>
#include <quests/QuestPort.h>
#include <quests/rules/Journal.h>
#include <set>
#include <tuple>

namespace Coop::Tests
{
// 12728 clears a stale entry and reads the array again, even after clearing the last one.
struct StoredAliases
{
    struct Array
    {
        unsigned remaining{};
    } entries;

    bool freed{};
    bool readAfterFree{};

    void Load()
    {
        AliasArrayWalks<Array, StoredAliases> walks;
        decltype(walks)::Frame walk;
        walks.Begin(walk, &entries);
        --entries.remaining; // 12719
        if (!walks.Defer(&entries, this) && !entries.remaining)
            freed = true; // 12047
        readAfterFree = freed; // 12728, before it releases the array's lock
        if (auto* after = walks.End(walk); after && !after->entries.remaining)
            after->freed = true;
    }
};

struct FakeQuests final : QuestPort
{
    std::map<uint32_t, QuestRecord> records;
    std::map<uint32_t, uint16_t> privateFlags;
    std::set<uint32_t> unavailable, unloaded;
    std::map<uint32_t, StoredAliases> stale;
    std::vector<std::pair<uint32_t, uint32_t>> released;
    std::vector<JournalNotice> log, notices;
    std::vector<std::pair<uint32_t, FinishNotice>> status;
    std::vector<uint32_t> dialogue;
    std::vector<std::pair<StoryDeed, ActorKey>> raised;
    std::map<uint32_t, StorySchema> schemas;
    std::map<uint32_t, StoryReference> handles;
    std::map<uint32_t, int> reads;
    std::map<ActionId, uint32_t> drops; // this game's twin of an item created while the party plays
    std::vector<RoleTarget> roles;
    bool itemFails{};
    int restores{}, opened{}, inspected{};

    std::vector<uint32_t> Quests() override
    {
        std::vector<uint32_t> result;
        result.reserve(records.size());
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
    // Each start keeps its own words (25098). A journal line reads the start it was written in, the HUD the current one.
    std::map<uint32_t, std::map<uint32_t, QuestText>> starts;
    std::vector<QuestText> said;
    // The player's list (40510): {quest, objective, start} and the state it was listed in.
    std::map<std::tuple<uint32_t, uint16_t, uint32_t>, uint8_t> listed;
    bool Word(uint32_t aForm, const QuestText& aText) override
    {
        auto& text = records.at(aForm).text;
        const bool started = text.instance != aText.instance;
        starts[aForm][aText.instance] = aText;
        text = aText;
        return started;
    }
    std::optional<LocatedRole> Locate(uint32_t, const RoleTarget& aRole) override
    {
        const auto& target = aRole.role.target;
        const bool drop = !target.form && target.birth != ActionId{};
        if (unavailable.contains(aRole.form) || (drop && !drops.contains(target.birth)))
            return {};
        const auto form = drop ? drops.at(target.birth) : aRole.copy ? aRole.copy->form : aRole.form;
        if (roles.empty() || roles.back().role != aRole.role || roles.back().copy != aRole.copy)
            roles.push_back(aRole);
        if (aRole.role.kind == RoleKind::Location)
            return LocatedRole{{0, form}};
        const bool loading = unloaded.erase(form) != 0;
        if (loading && stale.contains(form))
            stale.at(form).Load();
        return LocatedRole{{form}, loading};
    }
    void Release(uint32_t aQuest, uint32_t aHandle) override
    {
        released.emplace_back(aQuest, aHandle);
    }
    std::function<void(uint32_t aQuest, uint32_t aSlot, uint32_t aHandle)> onBind; // 19652 on a lying item
    void Bind(uint32_t aQuest, uint32_t aSlot, uint32_t aHandle) override
    {
        if (onBind)
            onBind(aQuest, aSlot, aHandle);
    }
    std::vector<JournalNotice> History() override
    {
        return log;
    }
    void Append(const JournalNotice& aEntry) override
    {
        log.push_back(aEntry);
    }
    // 23933: the HUD shows it, the objective takes the state and 40510 lists it under the current start.
    std::vector<ObjectiveState> hud;
    void SetState(uint32_t aQuest, uint16_t aIndex, uint8_t aState)
    {
        hud.push_back({aIndex, aState});
        auto& record = records.at(aQuest);
        std::erase_if(record.objectives, [&](const ObjectiveState& aRow) { return aRow.index == aIndex; });
        if (aState)
            record.objectives.push_back({aIndex, aState});
        listed[{aQuest, aIndex, record.text.instance}] = aState;
    }
    void Notice(const JournalNotice& aEntry) override
    {
        notices.push_back(aEntry);
        if (aEntry.objective)
        {
            said.push_back(records.at(aEntry.quest).text);
            SetState(aEntry.quest, aEntry.index, aEntry.value);
        }
        if (!aEntry.objective)
        {
            log.push_back(aEntry);
            if (itemFails)
                records.at(aEntry.quest).flags |= kQuestComplete | kQuestFailed;
        }
    }
    void Restore(const QuestRecord& aRecord, FinishNotice aNotice, bool aSnapshot, bool aNewStart) override
    {
        ++restores;
        auto& current = records.at(aRecord.form);
        for (const auto& objective : aRecord.objectives)
        {
            const auto here = ObjectiveIn(current, objective.index);
            const auto step = StepObjective(aRecord, objective.index, here, aSnapshot, aNewStart);
            if (step.announce)
                SetState(aRecord.form, objective.index, step.state);
            else if (step.list || step.state != here)
                listed[{aRecord.form, objective.index, current.text.instance}] = step.state;
        }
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

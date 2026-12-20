#include <DynamicPersistence.h>
#include <Forms/BGSLocation.h>
#include <Forms/TESGlobal.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESQuest.h>
#include <Forms/TESWorldSpace.h>
#include <Functions/Core.h>
#include <Functions/References.h>
#include <Functions/SaveLoad.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <ScopedSet.h>
#include <TES.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Inventory/Aliases.h>
#include <adapters/Inventory/Drops.h>
#include <adapters/Quests/Journal.h>
#include <adapters/World/WorldRefs.h>
#include <algorithm>
#include <type_traits>
#include <utility>

namespace Coop::Native
{
namespace
{
static_assert(kStoryFlags == (TESQuest::Enabled | TESQuest::StageWait | TESQuest::Failed | TESQuest::Completed |
                              TESQuest::DisplayedInHUD));
thread_local bool s_replaying{};
thread_local const JournalNotice* s_entry{};

TESQuest* Quest(uint32_t aForm)
{
    return Cast<TESQuest>(TESForm::GetById(aForm));
}

QuestStageItem* Item(const JournalNotice& aEntry)
{
    auto* quest = Quest(aEntry.quest);
    auto* stage = quest ? quest->GetStage(aEntry.index) : nullptr;
    if (stage)
        for (auto* item : stage->items)
            if (item && item->index == aEntry.value && item->quest == quest && item->stage == stage)
                return item;
    return nullptr;
}

void WriteFlags(TESQuest& aQuest, uint16_t aMask, uint16_t aFlags)
{
    const auto flags = static_cast<uint16_t>((aQuest.flags & ~aMask) | (aFlags & aMask));
    if (flags != aQuest.flags)
    {
        aQuest.flags = flags;
        aQuest.MarkChanged(TESQuest::kChangeQuestFlags);
    }
}

QuestRole Role(TESQuest& aQuest, uint32_t aSlot)
{
    QuestRole role{aSlot};
    if (!aQuest.GetRefAlias(aSlot))
    {
        role.kind = RoleKind::Location;
        if (const auto* location = aQuest.GetAliasedLocation(aSlot))
            role.target.form = location->formID;
        return role;
    }
    const auto* ref = aQuest.GetAliasedRef(aSlot);
    if (!ref)
        return role;
    role.target.form = ref->formID;
    if (const auto drop = ref->IsTemporary() ? DropSubject(*ref) : std::nullopt; drop && SessionDrop(*drop))
    {
        role.target = {0, DropAction(*drop)};
        return role;
    }
    const auto* cell = ref->GetParentCellEx();
    if (!cell || ref->IsTemporary() || ref->formID == 0x14)
        return role;
    int32_t x{}, y{};
    const bool exterior = cell->worldspace && cell->GetGrid(x, y);
    role.cell = exterior ? cell->worldspace->formID : cell->formID;
    role.x = static_cast<int16_t>(x);
    role.y = static_cast<int16_t>(y);
    return role;
}

std::optional<LocatedRole> ReferenceRole(const TESObjectREFR* apRef, bool aPromoted = false)
{
    if (!apRef || apRef->IsDeleted())
        return {};
    const auto handle = apRef->GetHandle().handle.iBits;
    if (!handle)
        return {};
    return LocatedRole{{handle}, aPromoted};
}
} // namespace

std::vector<uint32_t> Journal::Quests()
{
    std::vector<uint32_t> result;
    if (auto* data = ModManager::Get())
        for (const auto* quest : data->quests)
            if (quest && quest->formID && !quest->IsTemporary())
                result.push_back(quest->formID);
    return result;
}

std::optional<QuestRecord> Journal::Read(uint32_t aQuest)
{
    auto* quest = Quest(aQuest);
    if (!quest)
        return {};
    QuestRecord row{aQuest, static_cast<uint16_t>(quest->flags & kStoryFlags), quest->currentStage};
    for (const auto* stage : quest->stages)
        if (stage && stage->IsDone())
            row.done.push_back(stage->stageIndex);
    std::ranges::sort(row.done);
    for (const auto* objective : quest->objectives)
        if (objective && objective->state)
            row.objectives.push_back({objective->index, objective->state});
    if (!quest->IsStopped())
        for (const auto* alias : quest->aliases)
            if (alias)
                row.roles.push_back(Role(*quest, alias->aliasId));
    if (const auto* words = quest->GetInstance(quest->currentInstanceID))
    {
        row.text.instance = words->id;
        for (const auto& name : words->names)
            row.text.names.push_back({name.alias, name.form});
        for (const auto& count : words->counts)
            if (count.global)
                row.text.counts.push_back({count.global->formID, count.value});
    }
    return row;
}

std::optional<uint16_t> Journal::Flags(uint32_t aQuest)
{
    if (const auto* quest = Quest(aQuest))
        return quest->flags;
    return {};
}

void Journal::Open(uint32_t aQuest, JournalStart aStart)
{
    const ScopedSet presenting(s_replaying, true);
    if (auto* quest = Quest(aQuest))
    {
        WriteFlags(*quest, kQuestStarted, aStart.flags);
        if (aStart.dialogue)
            quest->LoadDialogue();
    }
}

bool Journal::Word(uint32_t aQuest, const QuestText& aText)
{
    const ScopedSet presenting(s_replaying, true);
    auto* quest = Quest(aQuest);
    if (!quest || !aText.instance) // A quest that never started has no words.
        return false;
    auto* words = quest->GetInstance(aText.instance);
    if (!words)
    {
        // 25098 numbers the new start one above the current one.
        const auto before = std::exchange(quest->currentInstanceID, aText.instance - 1);
        quest->AddInstance();
        words = quest->GetInstance(aText.instance);
        if (!words)
        {
            quest->currentInstanceID = before;
            return false;
        }
        quest->currentInstanceID = before;
    }
    const bool started = std::exchange(quest->currentInstanceID, aText.instance) != aText.instance;
    words->names.Resize(aText.names.size());
    for (uint32_t i = 0; i < words->names.length; ++i)
        words->names[i] = {aText.names[i].slot, aText.names[i].form};
    std::vector<TESQuest::Instance::Count> counts;
    for (const auto& count : aText.counts)
        if (auto* global = Cast<TESGlobal>(TESForm::GetById(count.global)))
            counts.push_back({global, count.value});
    words->counts.Resize(counts.size());
    for (uint32_t i = 0; i < words->counts.length; ++i)
        words->counts[i] = counts[i];
    return started;
}

BGSLocation* Journal::Location(uint32_t aForm)
{
    return aForm ? Cast<BGSLocation>(TESForm::GetById(aForm)) : nullptr;
}

std::optional<LocatedRole> Journal::Locate(uint32_t aQuest, const RoleTarget& aRole)
{
    const ScopedSet presenting(s_replaying, true);
    auto* quest = Quest(aQuest);
    const auto& role = aRole.role;
    if (!quest || quest->IsStopped() || !quest->GetAlias(role.slot))
        return {};
    const bool reference = quest->GetRefAlias(role.slot) != nullptr;
    if (reference != (role.kind != RoleKind::Location))
        return {};
    if (!reference)
    {
        if (aRole.form && !Location(aRole.form))
            return {};
        return LocatedRole{{0, aRole.form}};
    }
    if (aRole.copy)
    {
        const auto held = m_copies.Resolve(*aRole.copy);
        return ReferenceRole(held.Get());
    }
    if (NamesDrop(role.target))
        return ReferenceRole(ResolveDrop(DropId(role.target.birth)));
    if (role.target.birth != ActionId{})
    {
        const HeldObject held({aRole.form, aRole.handle});
        return ReferenceRole(held.Get());
    }
    if (!aRole.form)
        return LocatedRole{};
    bool promoted{};
    auto* ref = Cast<TESObjectREFR>(TESForm::GetById(aRole.form));
    if (!ref && role.cell)
        ref = TESObjectREFR::LoadFromPlugin(aRole.form, role.cell, role.x, role.y, quest, &promoted);
    else if (ref && role.cell && !ref->IsDeleted() && !ref->IsPersistent())
        if (auto* manager = BGSDynamicPersistenceManager::Get())
            promoted = manager->Promote(ref, quest);
    return ReferenceRole(ref, promoted);
}

void Journal::Release(uint32_t aQuest, uint32_t aHandle)
{
    const ScopedSet presenting(s_replaying, true);
    auto* quest = Quest(aQuest);
    auto* manager = BGSDynamicPersistenceManager::Get();
    if (!quest || !manager)
        return;
    TESObjectREFR* ref{};
    ENGINE_FUNCTION(resolve, 17201);
    resolve(aHandle, ref);
    if (ref)
    {
        // Use the quest release path. Skyrim can queue a demotion for an actor.
        ENGINE_FUNCTION(demote, 15331);
        demote(manager, ref, quest, false);
        ref->handleRefObject.DecRefHandle();
    }
}

void Journal::Bind(uint32_t aQuest, uint32_t aSlot, uint32_t aHandle)
{
    const ScopedSet presenting(s_replaying, true);
    auto* quest = Quest(aQuest);
    auto* alias = quest ? quest->GetRefAlias(aSlot) : nullptr;
    // HeldObject refuses every item, so a binding taken from one would never run.
    static_assert(!std::is_invocable_v<decltype(&BindItem), const HeldObject&, BGSBaseAlias&>);
    static_assert(!std::is_invocable_v<decltype(&BindItem), TESObjectREFR&, BGSBaseAlias&>);
    if (alias)
        BindItem(HeldItem(aHandle), *alias);
}

std::vector<JournalNotice> Journal::History()
{
    std::vector<JournalNotice> result;
    if (auto* player = PlayerCharacter::Get())
        for (const auto* item : player->journal)
            if (item && item->quest && item->stage && item->journal)
                result.push_back({item->quest->formID, item->stage->stageIndex, item->index});
    std::ranges::reverse(result);
    return result;
}

void Journal::Append(const JournalNotice& aEntry)
{
    const ScopedSet presenting(s_replaying, true);
    auto* player = PlayerCharacter::Get();
    auto* item = Item(aEntry);
    if (!player || !item || !item->journal)
        return;
    const ScopedSet scope(s_entry, &aEntry);
    ENGINE_FUNCTION(append, 40509);
    ENGINE_FUNCTION(record, 25076);
    if (append(player, item))
        record(item->quest, aEntry.index, aEntry.value);
}

void Journal::Notice(const JournalNotice& aEntry)
{
    const ScopedSet presenting(s_replaying, true);
    auto* quest = Quest(aEntry.quest);
    if (!quest || !PlayerCharacter::Get())
        return;
    if (aEntry.objective)
    {
        for (auto* objective : quest->objectives)
            if (objective && objective->index == aEntry.index)
            {
                objective->SetState(aEntry.value);
                return;
            }
        return;
    }
    if (auto* item = Item(aEntry))
    {
        const ScopedSet scope(s_entry, &aEntry);
        item->stage->SetDone(true);
        quest->currentStage = std::max(quest->currentStage, aEntry.index);
        quest->MarkChanged(TESQuest::kChangeStages);
        ENGINE_FUNCTION(execute, 25260);
        execute(item, true); // The host already evaluated this log item's conditions.
    }
}

bool Journal::Replaying()
{
    return s_replaying;
}

bool Journal::IsReplay(const TESQuestStageEvent& aEvent)
{
    return s_entry && s_entry->quest == aEvent.formId && s_entry->index == aEvent.stageId &&
           s_entry->value == aEvent.item;
}

void Journal::FinishItem(const TESQuestStageEvent& aEvent)
{
    // SkyrimVM's no-fragment branch at 53987 invokes vtable slot 1.
    if (aEvent.callback)
        aEvent.callback->Run();
}

void Journal::Restore(const QuestRecord& aQuest, FinishNotice aNotice, bool aSnapshot, bool aNewStart)
{
    const ScopedSet presenting(s_replaying, true);
    auto* quest = Quest(aQuest.form);
    if (!quest)
        return;
    bool stages = quest->currentStage != aQuest.stage;
    for (auto* stage : quest->stages)
    {
        if (!stage)
            continue;
        const bool done = std::ranges::binary_search(aQuest.done, stage->stageIndex);
        if (stage->IsDone() != done)
        {
            stage->SetDone(done);
            stages = true;
        }
    }
    if (stages)
    {
        quest->currentStage = aQuest.stage;
        quest->MarkChanged(TESQuest::kChangeStages);
    }
    for (auto* objective : quest->objectives)
    {
        if (!objective || objective->parent != quest)
            continue;
        const auto step = m_objective(aQuest, objective->index, objective->state, aSnapshot, aNewStart);
        if (step.announce)
            objective->SetState(step.state);
        if (objective->state != step.state)
        {
            objective->state = step.state;
            quest->MarkChanged(TESQuest::kChangeObjectives);
        }
        else if (!step.list)
            continue;
        ENGINE_FUNCTION(list, 40510); // One entry for each objective and start.
        if (auto* player = PlayerCharacter::Get())
            list(player, objective, quest->currentInstanceID);
    }
    if (aNotice == FinishNotice::Fail)
    {
        WriteFlags(*quest, kQuestComplete, 0);
        quest->SetFailed(true);
    }
    else if (aNotice == FinishNotice::Complete)
        quest->SetCompleted(true);
    WriteFlags(*quest, kStoryFlags, aQuest.flags);
}
} // namespace Coop::Native

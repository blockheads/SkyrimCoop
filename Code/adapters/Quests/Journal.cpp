#include <Forms/BGSLocation.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESQuest.h>
#include <Forms/TESWorldSpace.h>
#include <Functions/Core.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <ScopedSet.h>
#include <TES.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Quests/Journal.h>
#include <adapters/World/WorldRefs.h>
#include <algorithm>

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

bool ReferenceRole(TESQuest& aQuest, BGSBaseAlias& aAlias, TESObjectREFR* apRef, bool aClear)
{
    if (!aClear && (!apRef || apRef->IsDeleted()))
        return false;
    const auto id = aAlias.aliasId;
    if (aQuest.GetAliasedRef(id) != apRef)
    {
        if (aClear)
            aQuest.ClearRefAlias(&aAlias);
        else
            aQuest.ForceRefIntoAlias(id, apRef);
    }
    return aQuest.GetAliasedRef(id) == apRef;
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

bool Journal::Fill(uint32_t aQuest, const RoleTarget& aRole)
{
    const ScopedSet presenting(s_replaying, true);
    auto* quest = Quest(aQuest);
    const auto& role = aRole.role;
    if (!quest || quest->IsStopped())
        return false;
    auto* alias = quest->GetAlias(role.slot);
    const bool reference = quest->GetRefAlias(role.slot) != nullptr;
    if (!alias || reference != (role.kind != RoleKind::Location))
        return false;
    if (role.kind == RoleKind::Location)
    {
        auto* location = aRole.form ? Cast<BGSLocation>(TESForm::GetById(aRole.form)) : nullptr;
        if (aRole.form && !location)
            return false;
        if (quest->GetAliasedLocation(role.slot) != location)
        {
            if (location)
                quest->ForceLocationIntoAlias(role.slot, location);
            else
                quest->ClearLocationAlias(alias);
        }
        return quest->GetAliasedLocation(role.slot) == location;
    }
    if (aRole.copy)
    {
        const auto held = m_copies.Resolve(*aRole.copy);
        return ReferenceRole(*quest, *alias, held.Get(), false);
    }
    if (role.target.birth != ActionId{})
    {
        const HeldObject held({aRole.form, aRole.handle});
        return ReferenceRole(*quest, *alias, held.Get(), false);
    }
    auto* ref = aRole.form ? Cast<TESObjectREFR>(TESForm::GetById(aRole.form)) : nullptr;
    if (!ref && aRole.form && role.cell)
        ref = TESObjectREFR::LoadFromPlugin(aRole.form, role.cell, role.x, role.y, quest);
    return ReferenceRole(*quest, *alias, ref, !aRole.form);
}

void Journal::ClearRoles(uint32_t aQuest)
{
    const ScopedSet presenting(s_replaying, true);
    auto* quest = Quest(aQuest);
    if (!quest)
        return;
    for (auto* alias : quest->aliases)
    {
        if (!alias)
            continue;
        if (quest->GetRefAlias(alias->aliasId))
        {
            if (quest->GetAliasedRef(alias->aliasId))
                quest->ClearRefAlias(alias);
        }
        else if (quest->GetAliasedLocation(alias->aliasId))
            quest->ClearLocationAlias(alias);
    }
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
    struct Callback
    {
        virtual void Destroy(bool aFree) = 0;
        virtual void Run() = 0;
    };
    if (aEvent.callback)
        static_cast<Callback*>(aEvent.callback)->Run();
}

void Journal::Restore(const QuestRecord& aQuest, FinishNotice aNotice, bool aSnapshot)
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
        const auto wanted = m_objective(aQuest, objective->index);
        if (objective->state == wanted)
            continue;
        if (!aSnapshot)
            objective->SetState(wanted);
        if (objective->state != wanted)
        {
            objective->state = wanted;
            quest->MarkChanged(TESQuest::kChangeObjectives);
            ENGINE_FUNCTION(refresh, 40510);
            if (auto* player = PlayerCharacter::Get())
                refresh(player, objective, quest->currentInstanceID);
        }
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

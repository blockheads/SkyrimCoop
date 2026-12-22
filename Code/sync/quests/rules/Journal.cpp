#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>
#include <quests/rules/Journal.h>
#include <set>
#include <core/rules/Object.h>

namespace Coop
{
StageAction DecideStage(bool aHost, bool aShared, bool aReplay)
{
    if (aReplay || (!aHost && aShared))
        return StageAction::Withhold;
    return aShared ? StageAction::Observe : StageAction::Vanilla;
}

JournalCopy CatchUp(const QuestRecord& aQuest, uint64_t aChanged, uint64_t aSaved)
{
    const bool empty = !aQuest.stage && aQuest.done.empty() && aQuest.objectives.empty();
    if (aChanged == kJournalBaseline && empty && !aQuest.flags)
        return JournalCopy::None;
    if (aChanged > aSaved)
        return JournalCopy::WithLog;
    // Force/Clear, Reset and a new count need not set a save change bit. Created targets also need local identities.
    if (!aQuest.roles.empty() || !aQuest.text.counts.empty() || (aChanged > kJournalBaseline && empty))
        return JournalCopy::State;
    return JournalCopy::None;
}

JournalStart BeginJournal(uint16_t aBefore, uint16_t aAfter, bool aLiveEntry)
{
    constexpr uint16_t startsEnabled = 0x10;
    const auto started = aAfter & kQuestStarted;
    const auto flags = static_cast<uint16_t>(started ? started : aLiveEntry ? kQuestRunning : aBefore & kQuestStarted);
    return {flags, flags && !(aBefore & (kQuestStarted | startsEnabled))};
}

FinishNotice FinishJournal(uint16_t aNow, uint16_t aAfter, bool aSnapshot)
{
    // The selected log item may already have issued the message. Failure sets both flags.
    if (aSnapshot)
        return FinishNotice::None;
    if (aAfter & kQuestFailed)
        return aNow & kQuestFailed ? FinishNotice::None : FinishNotice::Fail;
    if ((aAfter & kQuestComplete) && !(aNow & kQuestComplete))
        return FinishNotice::Complete;
    return FinishNotice::None;
}

uint8_t ObjectiveIn(const QuestRecord& aRecord, uint16_t aIndex)
{
    const auto it = std::ranges::find(aRecord.objectives, aIndex, &ObjectiveState::index);
    return it == aRecord.objectives.end() ? 0 : it->state;
}

ObjectiveStep StepObjective(const QuestRecord& aRecord, uint16_t aIndex, uint8_t aHere, bool aSnapshot, bool aNewStart)
{
    const auto state = ObjectiveIn(aRecord, aIndex);
    return {state, state != aHere && !aSnapshot, state && aNewStart};
}

QuestText ShareText(QuestText aText)
{
    std::erase_if(aText.names, [](const QuestName& aName) { return !aName.form || aName.form >= 0xff000000; });
    std::erase_if(aText.counts, [](const QuestCount& aCount) { return !aCount.global || aCount.global >= 0xff000000; });
    return aText;
}

QuestRole NameRole(QuestRole aRole, ActorLife aActor, ObjectId aObject)
{
    if (aRole.target.form < 0xff000000)
        return aRole;
    if (aRole.kind == RoleKind::Reference)
    {
        if (aActor != ActorLife{})
            return {aRole.slot, RoleKind::Actor, {}, aActor};
        if (aObject.form == aRole.target.form && ValidObject(aObject))
            return {aRole.slot, RoleKind::Reference, aObject};
    }
    return {aRole.slot, RoleKind::Unshared};
}

bool NewlyFilled(const QuestRole& aRole, const RoleAddress& aHere, const RoleAddress* apShown)
{
    return aRole.kind == RoleKind::Reference && aHere.handle && (!apShown || *apShown != aHere);
}

bool AliasFillCandidate(bool aLocalPlayer, bool aPlayerCopy) noexcept
{
    return !aLocalPlayer && !aPlayerCopy;
}

namespace
{
bool ValidText(const QuestText& aText)
{
    if (aText.names.size() > 4096 || aText.counts.size() > 4096 ||
        (!aText.instance && (!aText.names.empty() || !aText.counts.empty())))
        return false;
    std::set<uint32_t> slots, globals;
    for (const auto& name : aText.names)
        if (!name.form || name.form >= 0xff000000 || !slots.insert(name.slot).second)
            return false;
    for (const auto& count : aText.counts)
        if (!count.global || count.global >= 0xff000000 || !std::isfinite(count.value) ||
            !globals.insert(count.global).second)
            return false;
    return true;
}
} // namespace

bool ValidQuest(const QuestRecord& aRecord)
{
    if (!ValidText(aRecord.text))
        return false;
    if (!aRecord.form || aRecord.form >= 0xff000000 || (aRecord.flags & ~kStoryFlags) ||
        aRecord.done.size() > 4096 || aRecord.objectives.size() > 4096 || aRecord.roles.size() > 4096 ||
        !std::ranges::is_sorted(aRecord.done) ||
        std::ranges::adjacent_find(aRecord.done) != aRecord.done.end() ||
        (!(aRecord.flags & kQuestStarted) && !aRecord.roles.empty()))
        return false;
    std::set<uint16_t> objectives;
    for (const auto& objective : aRecord.objectives)
        if (!objective.state || objective.state > 5 || !objectives.insert(objective.index).second)
            return false;
    std::set<uint32_t> slots;
    for (const auto& role : aRecord.roles)
    {
        if (!slots.insert(role.slot).second || role.kind > RoleKind::Unshared || role.cell >= 0xff000000)
            return false;
        if (role.kind == RoleKind::Actor)
        {
            if (role.actor.actor == SubjectId{} || role.actor.life == LifeId{})
                return false;
        }
        else if (role.actor != ActorLife{})
            return false;
        if (role.target != ObjectId{} && !(NamesDrop(role.target) && role.kind == RoleKind::Reference) &&
            (!ValidObject(role.target) || (role.kind != RoleKind::Reference &&
                                          !(role.kind == RoleKind::Location && role.target.birth == ActionId{}))))
            return false;
        if (role.cell && (role.kind != RoleKind::Reference || !role.target.form || role.target.birth != ActionId{}))
            return false;
    }
    return true;
}

std::vector<JournalNotice> MissingEntries(std::span<const JournalNotice> aHere,
                                          std::span<const JournalNotice> aHistory)
{
    // A repeatable stage may have selected the same log item more than once.
    std::map<std::tuple<uint32_t, uint16_t, uint8_t>, size_t> counts;
    for (const auto& entry : aHere)
        ++counts[{entry.quest, entry.index, entry.value}];
    std::vector<JournalNotice> result;
    for (const auto& entry : aHistory)
    {
        auto& count = counts[{entry.quest, entry.index, entry.value}];
        if (count)
            --count;
        else
            result.push_back(entry);
    }
    return result;
}

bool ValidJournal(const JournalPage& aPage)
{
    if (aPage.snapshot ? !aPage.notices.empty() : !aPage.history.empty())
        return false;
    for (const auto& entry : aPage.history)
        if (!entry.quest || entry.quest >= 0xff000000 || entry.objective)
            return false;
    std::set<uint32_t> quests;
    for (const auto& record : aPage.records)
        if (!ValidQuest(record) || !quests.insert(record.form).second)
            return false;
    for (const auto& notice : aPage.notices)
        if (!quests.contains(notice.quest) || (notice.objective && notice.value > 5))
            return false;
    return true;
}
} // namespace Coop

#include <algorithm>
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
    // Force/Clear and Reset need not set a save change bit. Created targets also need local identities.
    if (!aQuest.roles.empty() || (aChanged > kJournalBaseline && empty))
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

bool ValidQuest(const QuestRecord& aRecord)
{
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
        if (role.target != ObjectId{} &&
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

ObjectiveWrite JournalObjective::Restore(uint8_t aState, bool aSnapshot, bool aTried) const
{
    if (aState == wanted)
        return ObjectiveWrite::Keep;
    return aSnapshot || aTried ? ObjectiveWrite::Direct : ObjectiveWrite::Notify;
}

std::optional<uint64_t> CheckDynamicRoles(uint64_t aNow, uint64_t aNext, bool aJoining)
{
    if (!aJoining && aNow < aNext)
        return {};
    return aNow + 1000;
}

AliasTracking TrackRole(const QuestRole& aRole)
{
    const auto ref = aRole.target.form;
    return {ref && ref != 0x14 && aRole.kind == RoleKind::Reference, ref >= 0xff000000};
}

QuestEdit RecordQuest(const QuestRecord* apPrevious, const QuestRecord& aNext, bool aNotice, bool aInitial,
                      bool aTouched)
{
    if (apPrevious && *apPrevious == aNext && !aNotice)
        return QuestEdit::Ignore;
    if (!aInitial)
        return QuestEdit::Publish;
    return aTouched ? QuestEdit::Remember : QuestEdit::Baseline;
}

bool SharedJournal(std::optional<bool> aPersonal)
{
    return !aPersonal.value_or(false);
}

bool SubstituteRole(bool aHost)
{
    return !aHost;
}

std::optional<RoleAddress> ReadRole(bool aShared, bool aStopped, const RoleAddress* apRole)
{
    if (!aShared)
        return {};
    if (aStopped)
        return RoleAddress{};
    if (apRole)
        return *apRole;
    return {};
}

bool AcceptJournal(bool aHost, bool aInstalled, const JournalPage& aPage)
{
    return !aHost && (aInstalled || aPage.snapshot) && ValidJournal(aPage);
}

AliasPlan LookupRole(const QuestRole& aRole, ActorLife aLocal, const Representation* apActor)
{
    if (aRole.kind == RoleKind::Unshared)
        return {};
    RoleTarget target{aRole};
    if (aRole.kind == RoleKind::Actor)
    {
        if (aRole.actor == aLocal)
            target.form = 0x14;
        else
        {
            if (!apActor || !apActor->ready || !apActor->binding || apActor->binding->body != aRole.actor ||
                apActor->record.actor.body != aRole.actor)
                return {AliasLookup::Missing};
            target.copy = apActor->binding;
        }
    }
    else if (aRole.target.birth != ActionId{})
        return {AliasLookup::Object, target};
    else
        target.form = aRole.target.form;
    return {AliasLookup::Locate, target};
}

AliasChange ShowRole(const QuestRole& aRole, const std::optional<LocatedRole>& aTarget)
{
    return {aTarget ? aTarget->address : RoleAddress{},
            !aTarget || aRole.kind == RoleKind::Actor || aRole.target.birth != ActionId{},
            aTarget && aTarget->promoted};
}

AliasPromotion HoldAlias(const AliasPromotion* apPrevious, uint32_t aQuest)
{
    return apPrevious ? *apPrevious : AliasPromotion{aQuest};
}

bool ReleaseAlias(const AliasPromotion& aPromotion)
{
    return aPromotion.quests.empty();
}

bool UpdateAliases(bool aRetry, const ShownRoles& aShown, const ShownRoles& aPrevious)
{
    return !aRetry || aShown != aPrevious;
}

bool RetryAliases(bool aRetry, std::span<const QuestRole> aRoles)
{
    return aRetry && !aRoles.empty();
}

std::optional<PageOpening> OpenJournal(bool aShared, std::optional<uint16_t> aBefore, uint16_t aFlags, bool aLive)
{
    if (!aShared || !aBefore)
        return {};
    return PageOpening{BeginJournal(*aBefore, aFlags, aLive), !(aFlags & kQuestStarted)};
}

bool JournalOpened(const std::set<uint32_t>& aOpened, uint32_t aQuest)
{
    return aOpened.contains(aQuest);
}

std::optional<FinishNotice> RestoreJournal(std::optional<uint16_t> aNow, uint16_t aFlags, bool aSnapshot)
{
    if (!aNow)
        return {};
    return FinishJournal(*aNow, aFlags, aSnapshot);
}

AliasRetries CheckAliases(const WaitingRoles& aWaiting, std::span<const JournalPage> aPages, uint64_t aNow,
                          uint64_t aNext)
{
    AliasRetries plan;
    if (aWaiting.empty())
        return plan;
    for (const auto& page : aPages)
        for (const auto& record : page.records)
            if (aWaiting.contains(record.form))
                plan.superseded.insert(record.form);
    if (aWaiting.size() > plan.superseded.size() && aNow >= aNext)
        plan.next = aNow + 250;
    return plan;
}

std::span<const QuestRole> RetryRoles(bool aShared, std::span<const QuestRole> aRoles)
{
    return aShared ? aRoles : std::span<const QuestRole>{};
}
} // namespace Coop

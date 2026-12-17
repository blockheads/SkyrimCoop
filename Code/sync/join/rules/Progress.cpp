#include <algorithm>
#include <cmath>
#include <join/rules/Personal.h>
#include <join/rules/Progress.h>
#include <tuple>
#include <utility>

namespace Coop
{
bool CanReadProgress(ProgressBoundary aBoundary, uint64_t aNow, std::optional<uint64_t> aUnavailable) noexcept
{
    constexpr uint64_t retryMs = 250;
    return aBoundary == ProgressBoundary::Exit || aBoundary == ProgressBoundary::Save || !aUnavailable ||
           aNow < *aUnavailable || aNow - *aUnavailable >= retryMs;
}

std::string_view ProgressNotice(ProgressResult aResult) noexcept
{
    if (aResult == ProgressResult::WriteFailed)
        return "Couldn't write your character file. Your local copy may be out of date.";
    if (aResult == ProgressResult::Unavailable)
        return "Couldn't read your character before leaving. Your local copy may be out of date.";
    return {};
}

SkillExperience ExperienceOf(const CharacterSheet& aSheet)
{
    SkillExperience result{};
    static_assert(result.size() == std::tuple_size_v<decltype(aSheet.skills)>);
    std::ranges::transform(aSheet.skills, result.begin(), &Skill::experience);
    return result;
}

SkillUpdates ChangedSkills(const SkillExperience& aBefore, const SkillExperience& aAfter)
{
    SkillUpdates changes;
    for (size_t i = 0; i < aAfter.size(); ++i)
        if (aAfter[i] != aBefore[i])
            changes.emplace(static_cast<uint8_t>(i), aAfter[i]);
    return changes;
}

bool ValidPractice(const SkillUpdates& aSkills)
{
    return std::ranges::all_of(aSkills, [](const auto& entry) {
        return entry.first < std::tuple_size_v<SkillExperience> && std::isfinite(entry.second) && entry.second >= 0;
    });
}

bool ScriptCheckDue(bool aHosting, uint64_t aNow, std::optional<uint64_t> aLastCheck) noexcept
{
    // Papyrus has no event for a variable write. Check silent changes within ten seconds of play
    // without binding quest scripts every frame or on each update timer registration.
    constexpr uint64_t intervalMs = 10000;
    return !aHosting && (!aLastCheck || aNow < *aLastCheck || aNow - *aLastCheck >= intervalMs);
}

std::optional<ScriptUpdates> ChangedScriptFields(const QuestStates& aReported, const QuestStates& aSeen)
{
    ScriptUpdates changes;
    for (const auto& [id, quest] : aSeen)
    {
        if (quest.fields.empty())
            continue;
        const auto old = aReported.find(id);
        if (old == aReported.end() || old->second.fields.size() != quest.fields.size())
            return {};
        QuestUpdate update{id};
        const auto& fields = old->second.fields;
        auto next = fields.begin();
        for (const auto& row : quest.fields)
        {
            const auto matches = [&](const ScriptField& field) {
                return field.name == row.name && field.script == row.script && field.kind == row.kind;
            };
            // The usual order takes one comparison. VM binding order can change between reads.
            const auto slot = matches(*next) ? next : std::ranges::find_if(fields, matches);
            ++next;
            if (slot == fields.end())
                return {};
            if (row.kind != FieldKind::ElapsedDays && slot->bits != row.bits)
                update.fields.push_back(row);
        }
        if (!update.fields.empty())
            changes.push_back(std::move(update));
    }
    return changes;
}

void RetainMissingQuests(QuestStates& aSeen, const QuestStates& aKnown)
{
    // A busy binding is no evidence that the character lost the quest. Current observations take priority.
    for (const auto& [id, quest] : aKnown)
    {
        if (aSeen.size() == kMaxPersonalQuests)
            break;
        aSeen.try_emplace(id, quest);
    }
}

const QuestStates& ScriptHistory::Reported(const ScriptViews& aViews) const
{
    return sent ? *sent : aViews.sheet;
}

const QuestStates& ScriptHistory::Latest(const ScriptViews& aViews) const
{
    return fileNewer ? aViews.file : Reported(aViews);
}

namespace
{
ScriptPlan SampleScripts(ScriptHistory aHistory, ScriptViews aViews, const QuestStates& aSeen)
{
    const auto& reported = aHistory.Reported(aViews);
    auto changes = ChangedScriptFields(reported, aSeen);
    if (!changes || (aViews.pending && !changes->empty()))
        return {std::move(aHistory), {}, true}; // Keep the baseline until the full read succeeds.
    if (changes->empty())
    {
        // A readable reversal after a bag write wins even though the host needs no edit.
        if (aHistory.fileNewer && !aSeen.empty())
        {
            const auto local = ChangedScriptFields(aViews.file, aSeen);
            if (!local || !local->empty())
                aHistory.fileNewer = false;
        }
        return {std::move(aHistory), {}, false};
    }
    // Copy only on the first edit. Preserve clocks and unobserved slots from the reported sheet.
    auto& sent = aHistory.sent ? *aHistory.sent : aHistory.sent.emplace(reported);
    if (Personal::ApplyScriptFields(&sent, *changes) != Personal::FieldResult::Updated)
        return {std::move(aHistory), {}, true};
    aHistory.fileNewer = false;
    return {std::move(aHistory), std::move(*changes), false};
}
} // namespace

ScriptPlan DecideScripts(ScriptHistory aHistory, ScriptViews aViews, const QuestStates& aSeen, ScriptRead aRead,
                         ProgressPlan aCheckpoint)
{
    if (aCheckpoint.report)
        return {{}, {}, true}; // A complete report replaces all queued rows and both baselines.
    if (aRead == ScriptRead::Reward)
    {
        // A marked report answers a repair only when it includes the refused binding.
        // The host can fill a gap only from its own older record.
        auto reward = aSeen;
        RetainMissingQuests(reward, aViews.repair ? aHistory.Latest(aViews) : aHistory.Reported(aViews));
        const bool missing = aViews.repair && reward.size() != aSeen.size();
        return {{std::move(reward), false}, {}, missing};
    }

    ScriptPlan plan{std::move(aHistory), {}, false};
    if (aRead == ScriptRead::Sample)
    {
        if (plan.keep.fileNewer && !aSeen.empty())
        {
            auto observed = aSeen;
            RetainMissingQuests(observed, aViews.file);
            plan = SampleScripts(std::move(plan.keep), aViews, observed);
        }
        else
            plan = SampleScripts(std::move(plan.keep), aViews, aSeen);
    }
    if (aCheckpoint.store && !plan.sheet)
        plan.keep.fileNewer = aSeen != plan.keep.Reported(aViews);
    return plan;
}

ProgressWork NextProgress(ProgressStamp aHandled, ProgressStamp aRevision, bool aHosting, ProgressFile aFile,
                          ProgressBoundary aBoundary, uint64_t aNow, std::optional<uint64_t> aLastSkillRead,
                          ProgressTrigger aTrigger)
{
    const auto idle = !aHosting && aFile == ProgressFile::Failed ? ProgressWork::Failed : ProgressWork::Idle;
    // A closed game cannot accept a report. Leave all play triggers pending, including the last skill use.
    if (!aTrigger.accepting && aBoundary == ProgressBoundary::Playing)
        return idle;
    // Sneak can award XP every frame. Keep the last use pending even if practice stops before the next read.
    constexpr uint64_t practiceMs = 5000;
    const bool practice = aRevision.skillUses != aHandled.skillUses &&
                          (!aLastSkillRead || aNow < *aLastSkillRead || aNow - *aLastSkillRead >= practiceMs);
    if (aTrigger.renamed || aRevision.events != aHandled.events || aBoundary != ProgressBoundary::Playing)
        return aHosting ? ProgressWork::ReadHost : ProgressWork::ReadGuest;
    if (!aHosting && aFile == ProgressFile::New)
        return ProgressWork::ReadGuest;
    if (!aHosting && aFile == ProgressFile::Retry)
        return ProgressWork::RetryStore;
    // One fallback read for an unreadable gain. Further attempts need other work or a bounded repair.
    const bool reward = aTrigger.reward && (!aTrigger.unavailable || aTrigger.fields || practice);
    if (!aHosting && (reward || aTrigger.repair))
        return ProgressWork::ReadGuest;
    if (practice)
        return ProgressWork::Practice;
    if (!aHosting && aTrigger.fields)
        return ProgressWork::Fields;
    return idle;
}

bool FullProgressRead(ProgressWork aWork, ActorLife aPrevious, ActorLife aCurrent) noexcept
{
    // Only a full report can establish the baseline for a replacement life.
    return aWork == ProgressWork::ReadHost || aWork == ProgressWork::ReadGuest ||
           ((aWork == ProgressWork::Practice || aWork == ProgressWork::Fields) && aPrevious != aCurrent);
}

namespace
{
// Compare regeneration, timers, held magic and camera movement at full checkpoints.
auto ProgressFields(const CharacterSheet& aSheet)
{
    return std::tie(aSheet.name, aSheet.level, aSheet.base, aSheet.tints, aSheet.weight, aSheet.experience,
                    aSheet.threshold, aSheet.skills, aSheet.perkPoints, aSheet.perks, aSheet.spells, aSheet.words,
                    aSheet.values, aSheet.permanent, aSheet.ingredients, aSheet.enchantments, aSheet.books,
                    aSheet.personal.training, aSheet.personal.favorites, aSheet.personal.globals,
                    aSheet.personal.counters);
}
} // namespace

std::optional<ProgressPlan> DecideProgress(const Character& aLast, const CharacterSheet& aReported,
                                           const Character& aSeen, bool aHosting, ProgressFile aFile,
                                           ProgressBoundary aBoundary, ProgressReports aReports)
{
    if (VerifyProgressFile(aHosting, aBoundary) && aReports.revisionChanged)
        return {};
    if (!aSeen.sheet || aSeen.body.actor == SubjectId{} || aSeen.body.life == LifeId{})
        return {};
    // A report queued for a retired life can be refused even when the sheet still matches.
    const bool playing = aBoundary == ProgressBoundary::Playing;
    const auto& sheet = *aSeen.sheet;
    const bool changed = playing ? ProgressFields(aReported) != ProgressFields(sheet) : aReported != sheet;
    // A row can return to its last full value before exit, even when the file already matches.
    const bool reverted = !playing && aReports.scripts && *aReports.scripts != sheet.personal.scripts;
    const bool report = aLast.body != aSeen.body || changed || reverted;
    const bool store = !aHosting && (aFile != ProgressFile::Saved || aLast.body != aSeen.body ||
                                     (playing ? report : aLast.sheet != aSeen.sheet) ||
                                     aLast.alive != aSeen.alive || aLast.bag != aSeen.bag);
    // Jail can reset XP to the file value after an intermediate practice report.
    // Neither a reset to that value nor a repair alone requires another disk write.
    const bool practice = aReports.practice && *aReports.practice != ExperienceOf(sheet);
    return ProgressPlan{report || practice || aReports.requested, store};
}

RepairStep PlanRepair(std::optional<ActorLife> aRequest, bool aPendingReward,
                      std::optional<ActorLife> aCurrent, unsigned aAttempts) noexcept
{
    if (!aRequest || aPendingReward)
        return RepairStep::None;
    if (aCurrent && aRequest != aCurrent)
        return RepairStep::Cancel;
    return aAttempts >= 2 ? RepairStep::FinalRead : RepairStep::Read;
}

bool FreshName(uint64_t aRead, uint64_t aPrevious, std::string_view aName, std::string_view aStored) noexcept
{
    return aRead != aPrevious && !aName.empty() && aName != aStored;
}

std::pair<ProgressFile, ProgressResult> StoredProgress(bool aWritten, ProgressWork aWork) noexcept
{
    if (aWritten)
        return {ProgressFile::Saved, ProgressResult::Ready};
    return {aWork == ProgressWork::RetryStore ? ProgressFile::Failed : ProgressFile::Retry,
            ProgressResult::WriteFailed};
}

bool VerifyProgressFile(bool aHosting, ProgressBoundary aBoundary) noexcept
{
    return !aHosting && aBoundary == ProgressBoundary::Exit;
}

bool StoreProgress(ProgressPlan aPlan, std::optional<bool> aStored) noexcept
{
    return aPlan.store || aStored == false;
}

MenuSignals MenuSignals::Closed(ProgressMenu aMenu)
{
    using enum ProgressMenu;
    switch (aMenu)
    {
    case Inventory:
    case Favorites:
    case Crafting:
    case Barter:
    case Container:
        return {true, true};
    case Gift:
        return {true, false};
    case Race:
    case Magic:
    case Book:
    case Training:
    case Stats:
        return {false, true};
    }
    return {};
}
} // namespace Coop

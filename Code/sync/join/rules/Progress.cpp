#include <algorithm>
#include <cmath>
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

ProgressWork NextProgress(ProgressStamp aHandled, ProgressStamp aRevision, bool aHosting, ProgressFile aFile,
                          ProgressBoundary aBoundary, uint64_t aNow, std::optional<uint64_t> aLastSkillRead,
                          bool aRenamed)
{
    // Sneak can award XP every frame. Keep the last use pending even if practice stops before the next read.
    constexpr uint64_t practiceMs = 5000;
    const bool practice = aRevision.skillUses != aHandled.skillUses &&
                          (!aLastSkillRead || aNow < *aLastSkillRead || aNow - *aLastSkillRead >= practiceMs);
    if (aRenamed || aRevision.events != aHandled.events || aBoundary != ProgressBoundary::Playing)
        return aHosting ? ProgressWork::ReadHost : ProgressWork::ReadGuest;
    if (!aHosting && aFile == ProgressFile::New)
        return ProgressWork::ReadGuest;
    if (!aHosting && aFile == ProgressFile::Retry)
        return ProgressWork::RetryStore;
    if (practice)
        return ProgressWork::Practice;
    return !aHosting && aFile == ProgressFile::Failed ? ProgressWork::Failed : ProgressWork::Idle;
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
                                           ProgressBoundary aBoundary, const QuestStates* apSentScripts)
{
    if (!aSeen.sheet || aSeen.body.actor == SubjectId{} || aSeen.body.life == LifeId{})
        return {};
    // A report queued for a retired life can be refused even when the sheet still matches.
    const bool playing = aBoundary == ProgressBoundary::Playing;
    const auto& sheet = *aSeen.sheet;
    const bool changed = playing ? ProgressFields(aReported) != ProgressFields(sheet) : aReported != sheet;
    // A row can return to its last full value before exit, even when the file already matches.
    const bool reverted = !playing && apSentScripts && *apSentScripts != sheet.personal.scripts;
    const bool report = aLast.body != aSeen.body || changed || reverted;
    const bool store = !aHosting && (aFile != ProgressFile::Saved || aLast.body != aSeen.body ||
                                     (playing ? report : aLast.sheet != aSeen.sheet) ||
                                     aLast.alive != aSeen.alive || aLast.bag != aSeen.bag);
    return ProgressPlan{report, store};
}
} // namespace Coop

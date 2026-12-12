#include <algorithm>
#include <cmath>
#include <join/rules/Progress.h>
#include <tuple>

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
    // A personal script can re-register on every update, raising frequent progress events.
    constexpr uint64_t intervalMs = 10000;
    return !aHosting && (!aLastCheck || aNow < *aLastCheck || aNow - *aLastCheck >= intervalMs);
}

bool ChangedScriptFields(const QuestStates& aReported, const QuestStates& aSeen)
{
    // Elapsed days advance on every read. The VM can visit bound scripts in another order.
    const auto same = [](const ScriptField& left, const ScriptField& right) {
        return left.script == right.script && left.name == right.name && left.kind == right.kind &&
               (left.kind == FieldKind::ElapsedDays || left.bits == right.bits);
    };
    // A missing quest can be busy. Only a positive observation warrants a new checkpoint.
    for (const auto& [id, quest] : aSeen)
    {
        if (quest.fields.empty())
            continue;
        const auto old = aReported.find(id);
        if (old == aReported.end() || !std::ranges::is_permutation(old->second.fields, quest.fields, same))
            return true;
    }
    return false;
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
                                           ProgressBoundary aBoundary, bool aCheckScripts)
{
    if (!aSeen.sheet || aSeen.body.actor == SubjectId{} || aSeen.body.life == LifeId{})
        return {};
    // A report queued for a retired life can be refused even when the sheet still matches.
    const bool playing = aBoundary == ProgressBoundary::Playing;
    const auto& sheet = *aSeen.sheet;
    const bool changed = playing ? ProgressFields(aReported) != ProgressFields(sheet) : aReported != sheet;
    const bool report = aLast.body != aSeen.body || changed ||
                        (playing && !aHosting && aCheckScripts &&
                         ChangedScriptFields(aReported.personal.scripts, sheet.personal.scripts));
    const bool store = !aHosting && (aFile != ProgressFile::Saved || aLast.body != aSeen.body ||
                                     (playing ? report : aLast.sheet != aSeen.sheet) ||
                                     aLast.alive != aSeen.alive || aLast.bag != aSeen.bag);
    return ProgressPlan{report, store};
}
} // namespace Coop

#include <join/rules/Progress.h>
#include <tuple>

namespace Coop
{
ProgressBoundary ProgressAt(ProgressBoundary aRequested, bool aHosting, uint64_t aNow,
                            std::optional<uint64_t> aChecked) noexcept
{
    // Health and effect timers change without events. Ordinary event reads must not postpone this comparison.
    constexpr uint64_t checkpointMs = 5000;
    if (!aHosting && aRequested == ProgressBoundary::Playing && aChecked && aNow >= *aChecked &&
        aNow - *aChecked >= checkpointMs)
        return ProgressBoundary::Checkpoint;
    return aRequested;
}

bool CanReadProgress(ProgressBoundary aBoundary, uint64_t aNow, std::optional<uint64_t> aUnavailable) noexcept
{
    constexpr uint64_t retryMs = 250;
    return aBoundary == ProgressBoundary::Exit || aBoundary == ProgressBoundary::Save || !aUnavailable ||
           aNow < *aUnavailable || aNow - *aUnavailable >= retryMs;
}

std::string_view ProgressNotice(ProgressResult aResult) noexcept
{
    if (aResult == ProgressResult::WriteFailed)
        return "Could not save your character. Check your local character folder and try leaving again.";
    if (aResult == ProgressResult::Unavailable)
        return "Your character isn't ready to save. Close any menus and try leaving again.";
    return {};
}

ProgressWork NextProgress(uint64_t aHandled, uint64_t aRevision, bool aHosting, ProgressFile aFile,
                          ProgressBoundary aBoundary)
{
    if (aRevision != aHandled || aBoundary != ProgressBoundary::Playing)
        return aHosting ? ProgressWork::ReadHost : ProgressWork::ReadGuest;
    if (aHosting || aFile == ProgressFile::Saved)
        return ProgressWork::Idle;
    if (aFile == ProgressFile::New)
        return ProgressWork::ReadGuest;
    // Give a failed write one retry without recapturing. A persistent failure waits for the next event or boundary.
    return aFile == ProgressFile::Retry ? ProgressWork::RetryStore : ProgressWork::Failed;
}

namespace
{
// Compare regeneration, timers, held magic and camera movement at full checkpoints.
auto ProgressFields(const CharacterSheet& aSheet)
{
    return std::tie(aSheet.name, aSheet.level, aSheet.base, aSheet.tints, aSheet.weight, aSheet.experience,
                    aSheet.threshold, aSheet.skills, aSheet.perkPoints, aSheet.perks, aSheet.spells, aSheet.words,
                    aSheet.values, aSheet.permanent, aSheet.ingredients, aSheet.enchantments, aSheet.personal.training,
                    aSheet.personal.favorites, aSheet.personal.globals);
}
} // namespace

std::optional<ProgressPlan> DecideProgress(const Character& aLast, const CharacterSheet& aReported,
                                           const Character& aSeen, bool aHosting, ProgressFile aFile,
                                           ProgressBoundary aBoundary)
{
    if (!aSeen.sheet || aSeen.body.actor == SubjectId{} || aSeen.body.life == LifeId{})
        return {};
    // A report queued for a retired life can be refused even when the sheet still matches.
    const bool playing = aBoundary == ProgressBoundary::Playing;
    const bool report = aLast.body != aSeen.body ||
                        (playing ? ProgressFields(aReported) != ProgressFields(*aSeen.sheet) : aReported != *aSeen.sheet);
    const bool store = !aHosting && (aFile != ProgressFile::Saved || aLast.body != aSeen.body ||
                                     (playing ? report : aLast.sheet != aSeen.sheet) ||
                                     aLast.alive != aSeen.alive || aLast.bag != aSeen.bag);
    return ProgressPlan{report, store};
}
} // namespace Coop

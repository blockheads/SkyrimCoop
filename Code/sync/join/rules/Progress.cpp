#include <join/rules/Progress.h>
#include <tuple>

namespace Coop
{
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
// Regeneration, timed effects, held magic and camera movement only matter at save or departure.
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

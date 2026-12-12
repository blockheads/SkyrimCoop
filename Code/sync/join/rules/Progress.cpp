#include <join/rules/Progress.h>
#include <tuple>

namespace Coop
{
bool ProgressDue(uint64_t aHandled, uint64_t aRevision, ProgressBoundary aBoundary)
{
    return aRevision != aHandled || aBoundary != ProgressBoundary::Playing;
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

ProgressStep DecideProgress(const CharacterSheet* apReported, const std::optional<CharacterSheet>& aRead,
                            ProgressBoundary aBoundary)
{
    if (!aRead)
        return ProgressStep::Retry;
    if (!apReported)
        return ProgressStep::Report;
    const bool same = aBoundary == ProgressBoundary::Playing ? ProgressFields(*apReported) == ProgressFields(*aRead)
                                                            : *apReported == *aRead;
    return same ? ProgressStep::Unchanged : ProgressStep::Report;
}
} // namespace Coop

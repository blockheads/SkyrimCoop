#include <join/rules/Progress.h>

namespace Coop
{
bool ProgressDue(std::optional<uint64_t> aLastProbe, uint64_t aNow, ProgressBoundary aBoundary)
{
    return aBoundary != ProgressBoundary::Playing || !aLastProbe || aNow < *aLastProbe || aNow - *aLastProbe >= 500;
}

namespace
{
bool Milestone(const ProgressFacts& aSaved, const ProgressFacts& aSeen)
{
    if (aSaved.level != aSeen.level || aSaved.perkPoints != aSeen.perkPoints || aSaved.training != aSeen.training ||
        aSaved.souls != aSeen.souls || aSaved.permanent != aSeen.permanent || aSaved.raceMenus != aSeen.raceMenus ||
        aSaved.looks != aSeen.looks || aSaved.perks != aSeen.perks || aSaved.spells != aSeen.spells ||
        aSaved.words != aSeen.words)
        return true;
    for (size_t i = 0; i < aSaved.skills.size(); ++i)
        if (aSaved.skills[i].level != aSeen.skills[i].level || aSaved.skills[i].legendary != aSeen.skills[i].legendary)
            return true;
    return false;
}
} // namespace

ProgressPlan DecideProgress(const ProgressFacts& aSaved, const ProgressFacts& aSeen,
                            std::optional<uint64_t> aDirtySince, uint64_t aNow, ProgressBoundary aBoundary)
{
    if (aBoundary == ProgressBoundary::Playing && aSaved == aSeen)
        return {};
    if (aBoundary != ProgressBoundary::Playing || Milestone(aSaved, aSeen))
        return {ProgressCapture::Report, aDirtySince};
    // Measure from the first change. Continuous skill use must not keep postponing the checkpoint.
    const auto since = aDirtySince && *aDirtySince <= aNow ? *aDirtySince : aNow;
    return {aNow - since >= 3000 ? ProgressCapture::Local : ProgressCapture::Wait, since};
}

ProgressWrites DecideProgressWrites(ProgressCapture aCapture, const CharacterSheet& aSheet,
                                    const CharacterSheet* apLocal, const CharacterSheet* apReported)
{
    if (aCapture == ProgressCapture::Wait)
        return {};
    const bool local = !apLocal || *apLocal != aSheet;
    const bool report =
        aCapture == ProgressCapture::Report && (apReported == apLocal ? local : !apReported || *apReported != aSheet);
    return {local, report};
}
} // namespace Coop

#include <algorithm>
#include <crime/rules/Settlement.h>

namespace Coop
{
std::optional<SkillUpdates> ServeSentence(PlayerId aHost, PlayerId aPlayer, const CharacterSheet* apSheet,
                                          uint32_t aLosses)
{
    if (aHost == aPlayer || !apSheet)
        return {};
    return SentenceLoss(*apSheet, aLosses);
}

PlayerId PayFineFirst(PlayerId aHost, PlayerId aPicker, bool aPresent)
{
    return aPresent ? aPicker : aHost;
}

bool ContinueEvidence(unsigned aProcessed)
{
    return aProcessed < 32;
}

EvidenceSource SourceOfEvidence(bool aDeparted)
{
    return aDeparted ? EvidenceSource::Departed : EvidenceSource::Playing;
}

EvidenceReturn ReturnConfiscation(HolderId aTarget, const ActorFacts& aCurrent, int32_t aDue, const int32_t* apHeld)
{
    return {apHeld ? std::min(aDue, *apHeld) : 0, EvidenceTarget(aTarget, aCurrent)};
}
} // namespace Coop

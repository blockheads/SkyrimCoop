#pragma once
#include <crime/rules/Alarms.h>

namespace Coop
{
[[nodiscard]] std::optional<SkillUpdates> ServeSentence(PlayerId aHost, PlayerId aPlayer, const CharacterSheet* apSheet,
                                                        uint32_t aLosses);
[[nodiscard]] PlayerId PayFineFirst(PlayerId aHost, PlayerId aPicker, bool aPresent);
enum class EvidenceSource : uint8_t
{
    Playing,
    Departed
};
struct EvidenceReturn
{
    int32_t count{};
    bool deposit{};
};
[[nodiscard]] bool ContinueEvidence(unsigned aProcessed);
[[nodiscard]] EvidenceSource SourceOfEvidence(bool aDeparted);
[[nodiscard]] EvidenceReturn ReturnConfiscation(HolderId aTarget, const ActorFacts& aCurrent, int32_t aDue,
                                                const int32_t* apHeld);
} // namespace Coop

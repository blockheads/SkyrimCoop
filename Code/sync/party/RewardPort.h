#pragma once
#include <Values/CharacterSheet.h>
#include <party/RewardTypes.h>
#include <atomic>
#include <memory>
#include <optional>

namespace Coop
{
struct RewardPort
{
    virtual ~RewardPort() = default;
    // A closed input gate is not a failed native attempt.
    [[nodiscard]] virtual bool Available() const = 0;
    virtual void Warn(RewardProblem aProblem, uint64_t aThrough, const StoryReward& aReward) = 0;
    // False means nothing queued. Completion can run on a VM worker after this game is gone.
    virtual bool Apply(const StoryReward& aReward, bool aQuiet, std::shared_ptr<std::atomic_bool> aCompleted) = 0;
    // A complete restorable sheet, or unavailable while native state is changing.
    [[nodiscard]] virtual std::optional<CharacterSheet> ReadSheet() = 0;
};
} // namespace Coop

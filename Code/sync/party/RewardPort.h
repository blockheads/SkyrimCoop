#pragma once
#include <Values/CharacterSheet.h>
#include <Values/StoryReward.h>
#include <atomic>
#include <memory>
#include <optional>

namespace Coop
{
struct RewardPort
{
    virtual ~RewardPort() = default;
    // False means nothing queued. Completion can run on a VM worker after this game is gone.
    virtual bool Apply(const StoryReward& aReward, bool aQuiet, std::shared_ptr<std::atomic_bool> aCompleted) = 0;
    // A complete restorable sheet, or unavailable while native state is changing.
    [[nodiscard]] virtual std::optional<CharacterSheet> ReadSheet() = 0;
};
} // namespace Coop

#pragma once
#include <Values/Identity.h>
#include <optional>
#include <string_view>

namespace Coop
{
[[nodiscard]] std::string_view DifficultyName(uint32_t aValue) noexcept;
[[nodiscard]] std::optional<uint32_t> DifficultyNumber(std::string_view aName) noexcept;

inline constexpr std::string_view kHostDifficultyOnly = "Only the host can change the difficulty.";
enum class DifficultyStep : uint8_t
{
    Ignore,
    Refuse,
    Publish
};
[[nodiscard]] DifficultyStep DecideDifficulty(PlayerId aHost, PlayerId aSender, uint32_t aChoice,
                                              std::optional<uint32_t> aShared) noexcept;

// Keep the previous value for the visit. Call on entry, host edits and local settings changes.
// Pass no shared value once on leaving to restore the guest's own choice.
struct DifficultyChange
{
    std::optional<uint32_t> previous;
    std::optional<uint32_t> apply;
};
[[nodiscard]] DifficultyChange FollowDifficulty(uint32_t aNative, std::optional<uint32_t> aShared,
                                                std::optional<uint32_t> aPrevious) noexcept;
} // namespace Coop

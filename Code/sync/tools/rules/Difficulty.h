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

// A missing native value means the player may have been replaced. Only pass an empty shared
// value on departure, when the guest's pre-transfer preference must be restored.
struct DifficultyChange
{
    std::optional<uint32_t> previous;
    std::optional<uint32_t> apply;
};
[[nodiscard]] DifficultyChange FollowDifficulty(std::optional<uint32_t> aNative, std::optional<uint32_t> aShared,
                                                std::optional<uint32_t> aPrevious) noexcept;

// The effective choice survives loads. Apply, publish and refuse are for this frame only.
struct DifficultyUpdate
{
    WorldId world{};
    std::optional<uint32_t> value;
    std::optional<uint32_t> apply;
    std::optional<uint32_t> publish;
    bool refuse{};
};
// Supply the native level on first hosting and after a native settings change.
[[nodiscard]] DifficultyUpdate SyncDifficulty(const DifficultyUpdate& aLast, WorldId aWorld, bool aHost,
                                              std::optional<uint32_t> aShared, std::optional<uint32_t> aNative,
                                              bool aChanged = false) noexcept;
} // namespace Coop

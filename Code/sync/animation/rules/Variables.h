#pragma once
#include <Values/GraphPlayback.h>
#include <span>

namespace Coop
{
// Compare the exact inputs the owner supplied. A copy's local graph may have written other values.
[[nodiscard]] std::optional<std::vector<WordChange>> ChangedWords(std::span<const uint32_t> aLast,
                                                                  std::span<const uint32_t> aCurrent);
[[nodiscard]] bool ValidChanges(const GraphInput& aInput);
[[nodiscard]] std::optional<std::vector<uint32_t>> ApplyChanges(std::vector<uint32_t> aLast,
                                                                std::span<const WordChange> aChanges);
enum class RecordInput : uint8_t
{
    AwaitPoint,
    Append,
    Compare
};
[[nodiscard]] RecordInput PlanRecording(bool aStarted, GraphOperation aOperation);
enum class WordUpdate : uint8_t
{
    Keep,
    Replace,
    Expand,
    Interrupt
};
struct PlaybackWords
{
    WordUpdate step{};
    std::vector<uint32_t> words;
};
[[nodiscard]] PlaybackWords DecodeInput(const GraphInput& aInput, std::vector<uint32_t> aPrevious);
} // namespace Coop

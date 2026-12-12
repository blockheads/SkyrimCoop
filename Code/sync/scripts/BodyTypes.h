#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace Coop
{
enum class BodyDrop : uint8_t
{
    State,
    Result,
    Arity,
    Member,
    Argument,
    Owner,
    Travelling,
    Rejected,
    StageLimit,
    Count
};

inline constexpr std::array<std::string_view, static_cast<size_t>(BodyDrop::Count)> kBodyDropNames{
    "state", "return_value", "arity", "member", "argument", "owner", "travelling", "rejected", "stage_limit"};

struct ScriptStatus
{
    std::vector<uint32_t> learned;
    std::array<uint64_t, kBodyDropNames.size()> dropped{};
    uint64_t skippedState{};
    [[nodiscard]] uint64_t Count(BodyDrop aReason) const
    {
        return dropped[static_cast<size_t>(aReason)];
    }
};
} // namespace Coop

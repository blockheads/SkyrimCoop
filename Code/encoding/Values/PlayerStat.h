#pragma once
#include <Values/Identity.h>
#include <Wire/Archive.h>
#include <string>

namespace Coop
{
inline constexpr uint32_t kMaxStatName = 1023;

enum class StatKind : uint8_t
{
    None,
    Query,
    Increment,
    Achievement
};

// A stat name or a numeric achievement. Neither endpoint accepts a script or function name.
struct PlayerStat
{
    StatKind kind{};
    std::string name;
    int32_t amount{};
    ActorLife body{};
    uint64_t ticket{};
    template <class T> void Fields(T& a) noexcept
    {
        a(kind, Wire::Blob(name, kMaxStatName), amount, body, ticket);
    }
    bool operator==(const PlayerStat&) const = default;
};

struct StatResult
{
    uint64_t ticket{};
    ActorLife body{};
    int32_t value{};
    std::string stats; // Only after IncrementStat, the same global block as the character sheet.
    template <class T> void Fields(T& a) noexcept
    {
        a(ticket, body, value, Wire::Blob(stats, 1u << 20));
    }
    bool operator==(const StatResult&) const = default;
};
} // namespace Coop

#pragma once
#include <Values/CharacterSheet.h>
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

// BodyCall targets a bound quest method and has no reply. These statics must resume one stack
// with a value or a completed write. Neither endpoint accepts a script or function name.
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
        a(ticket, body, value, Wire::Blob(stats, kMaxPersonalGlobalBytes));
    }
    bool operator==(const StatResult&) const = default;
};
} // namespace Coop

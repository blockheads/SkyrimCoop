#pragma once
#include <Values/Identity.h>
#include <Wire/Archive.h>
#include <vector>

namespace Coop
{
enum class StoryKind : uint8_t
{
    Empty,
    Player,
    Reference,
    Form,
    Number
};

struct StoryMember
{
    StoryKind kind{};
    uint32_t value{};
    template <class T> void Fields(T& a) noexcept
    {
        a(kind, value);
    }
    bool operator==(const StoryMember&) const = default;
};

// Only owner deeds travel upstream. The registered schema, character, quest and outcome belong to the host.
struct StoryDeed
{
    ActorLife player{};
    uint32_t type{};
    std::vector<StoryMember> members;
    template <class T> void Fields(T& a) noexcept
    {
        a(player, type, Wire::List(members, 6));
    }
    bool operator==(const StoryDeed&) const = default;
};
} // namespace Coop

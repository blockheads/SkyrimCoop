#pragma once
#include <cstdint>

namespace Coop
{
enum class WorldId : uint64_t
{
};
enum class PlayerId : uint32_t
{
};
enum class SubjectId : uint64_t
{
};
enum class LifeId : uint32_t
{
};
enum class ActionId : uint64_t
{
};
enum class ItemId : uint64_t
{
};
inline constexpr ItemId kGold{0xF};
inline constexpr uint32_t kPlayerRef = 0x14; // each game's own player

// An item dropped or placed while the party plays: the FF byte, bit 55 clear, then the action that named it.
// Placed ids have no high word. Alias ids have a plugin quest in that word, never FF.
[[nodiscard]] constexpr SubjectId DropId(ActionId aAction)
{
    return SubjectId{0xff00000000000000ULL | static_cast<uint64_t>(aAction)};
}

[[nodiscard]] constexpr bool SessionDrop(SubjectId aObject)
{
    const auto value = static_cast<uint64_t>(aObject);
    return value >> 55 == 0x1fe && (value & ((1ULL << 55) - 1)) != 0;
}

// What DropId turns back into this subject, or none.
[[nodiscard]] constexpr ActionId DropAction(SubjectId aObject)
{
    return SessionDrop(aObject) ? ActionId{static_cast<uint64_t>(aObject) & ((1ULL << 55) - 1)} : ActionId{};
}

struct ActorLife
{
    SubjectId actor{};
    LifeId life{};
    template <class T> void Fields(T& a) noexcept
    {
        a(actor, life);
    }
    bool operator==(const ActorLife&) const = default;
};
} // namespace Coop

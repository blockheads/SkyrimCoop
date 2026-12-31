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
inline constexpr uint32_t kPlayerBase = 7;   // and its base

// A form made while playing has FF as its top byte. Its number means nothing in another game.
template <class T> [[nodiscard]] constexpr bool IsCreated(T aForm)
{
    return aForm >= T{0xff000000};
}

// A form defined by a loaded plugin has a stable id across games with the same load order.
template <class T> [[nodiscard]] constexpr bool IsFileForm(T aForm)
{
    return aForm != T{} && !IsCreated(aForm);
}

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
    [[nodiscard]] constexpr bool WellFormed() const
    {
        return actor != SubjectId{} && life != LifeId{};
    }
    template <class T> void Fields(T& a) noexcept
    {
        a(actor, life);
    }
    bool operator==(const ActorLife&) const = default;
};
} // namespace Coop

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

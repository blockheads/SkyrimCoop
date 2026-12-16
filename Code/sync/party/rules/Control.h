#pragma once
#include <cstdint>

namespace Coop
{
enum class PickupQueue : uint8_t
{
    Keep,
    Drain,
    Deliver
};

// Facts from a single world's callback inbox. Re-sample when a callback can replace the world.
struct PlayerControl
{
    bool playing{}, replaced{}, fallen{};
    [[nodiscard]] bool Acting() const noexcept
    {
        return playing && !replaced;
    }
    [[nodiscard]] bool Control() const noexcept
    {
        return Acting() && !fallen;
    }
    [[nodiscard]] bool Ride(bool aPress) const noexcept
    {
        return aPress ? Control() : !replaced;
    }
    [[nodiscard]] bool Interact(bool aReady) const noexcept
    {
        return aReady && Control();
    }
    [[nodiscard]] PickupQueue Pickup(bool aReady) const noexcept
    {
        if (!aReady)
            return PickupQueue::Keep;
        return fallen ? PickupQueue::Drain : PickupQueue::Deliver;
    }
};

struct FrameActions
{
    bool endRest{};
    bool captureActors{};
};
[[nodiscard]] inline FrameActions PlanFrameActions(bool aAccepting, bool aReturning)
{
    return {!aAccepting, !aReturning};
}
[[nodiscard]] inline bool LeaveDeathState(bool aDisconnecting, bool aReplaced)
{
    return aDisconnecting && !aReplaced;
}
struct NoticeScope
{
    bool conversation{}, companions{}, recovery{}, tools{}, world{};
};
[[nodiscard]] inline NoticeScope ReceiveNotices(bool aChatOnly)
{
    return {true, true, true, true, !aChatOnly};
}
} // namespace Coop

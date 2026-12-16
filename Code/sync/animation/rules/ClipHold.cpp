#include <animation/rules/ClipHold.h>

namespace Coop
{
ClipTime ClipHeldUntil(ClipTime aStarted) noexcept
{
    return aStarted + kClipHeld;
}

bool HoldsClip(ClipTime aUntil, ClipTime aNow) noexcept
{
    return aNow < aUntil;
}
} // namespace Coop

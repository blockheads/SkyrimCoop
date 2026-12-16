#pragma once

namespace Engine
{
// Graph zero animates the player's third-person body even while GetNiNode returns
// the camera's first-person arms. A camera transition must not replace its registration.
[[nodiscard]] const void* GraphModel(auto& aActor)
{
    if (aActor.formID == 0x14)
        return aActor.Get3D1(false);
    return aActor.GetNiNode();
}
} // namespace Engine

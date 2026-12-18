#include <copy/rules/Noise.h>

namespace Coop
{
ActionNoise CountDownNoise(ActionNoise aNoise, float aSeconds)
{
    if (aNoise.timer > 0.f)
        aNoise.timer -= aSeconds;
    else
        aNoise.value = 0;
    return aNoise;
}
} // namespace Coop

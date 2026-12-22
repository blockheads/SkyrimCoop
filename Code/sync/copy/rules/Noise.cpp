#include <copy/rules/Noise.h>
#include <copy/rules/Representation.h>

namespace Coop
{
namespace
{
ActionNoise CountDownNoise(ActionNoise aNoise, float aSeconds)
{
    if (aNoise.timer > 0.f)
        aNoise.timer -= aSeconds;
    else
        aNoise.value = 0;
    return aNoise;
}
} // namespace

CopyUpkeep KeepCopy(CopyVitality aSeen, ActionNoise aNoise, float aSeconds)
{
    return {MaintainCopyLife(aSeen), CountDownNoise(aNoise, aSeconds)};
}
} // namespace Coop

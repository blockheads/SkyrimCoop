#include <cmath>
#include <physics/rules/Keyframed.h>

namespace Coop
{
bool SamePlace(const ObjectPose& aA, const ObjectPose& aB)
{
    // A reference read twice without a move reads the same; a script's move is whole units and degrees.
    constexpr float cUnits = 0.5f, cRadians = 0.005f;
    if (aA.cell != aB.cell)
        return false;
    constexpr float cTurn = 6.28318531f;
    for (size_t i = 0; i < 3; ++i)
    {
        // An angle may read 0 on one game and 2 pi on the other (SetAngle, 22054).
        const float turn = std::remainder(aA.rotation[i] - aB.rotation[i], cTurn);
        if (std::abs(aA.position[i] - aB.position[i]) > cUnits || std::abs(turn) > cRadians)
            return false;
    }
    return true;
}

std::optional<ObjectPose> PlaceToSend(const BodySetting& aSent, bool aTracked, const std::optional<ObjectPose>& aHere)
{
    if (aSent.motion != 4 || aTracked || !aHere || (aSent.place && SamePlace(*aSent.place, *aHere)))
        return {};
    return aHere;
}

bool KeepsKeyframe(uint32_t aMotion, bool aKeyframedNow)
{
    return aMotion == 4 && aKeyframedNow;
}

bool PlaceHere(const BodySetting& aSetting, const std::optional<ObjectPose>& aHere)
{
    return aSetting.motion == 4 && aSetting.place && aHere && !SamePlace(*aSetting.place, *aHere);
}
} // namespace Coop

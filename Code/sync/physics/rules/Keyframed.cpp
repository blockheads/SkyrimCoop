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
    for (size_t i = 0; i < 3; ++i)
        if (std::abs(aA.position[i] - aB.position[i]) > cUnits || std::abs(aA.rotation[i] - aB.rotation[i]) > cRadians)
            return false;
    return true;
}

std::optional<ObjectPose> PlaceToSend(const BodySetting& aSent, bool aTracked, const std::optional<ObjectPose>& aHere)
{
    if (aSent.motion != 4 || aTracked || !aHere || (aSent.place && SamePlace(*aSent.place, *aHere)))
        return {};
    return aHere;
}

bool PlaceHere(const BodySetting& aSetting, const std::optional<ObjectPose>& aHere)
{
    return aSetting.motion == 4 && aSetting.place && aHere && !SamePlace(*aSetting.place, *aHere);
}
} // namespace Coop

#include <cmath>
#include <core/rules/Body.h>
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

bool SamePose(const KeyframedPose& aA, const KeyframedPose& aB)
{
    if (!SamePlace(aA.place, aB.place))
        return false;
    if (aA.parts.size() != aB.parts.size())
        return true;
    constexpr float cUnits = 0.5f, cTurn = 0.99999f; // |dot| of two unit quaternions about 0.5 degrees apart
    for (size_t i = 0; i < aA.parts.size(); ++i)
    {
        const auto& a = aA.parts[i];
        const auto& b = aB.parts[i];
        if (std::abs(a.position.x - b.position.x) > cUnits || std::abs(a.position.y - b.position.y) > cUnits ||
            std::abs(a.position.z - b.position.z) > cUnits || std::abs(Dot(a.rotation, b.rotation)) < cTurn)
            return false;
    }
    return true;
}

std::optional<KeyframedPose> PlaceToSend(const BodySetting& aSent, bool aTracked,
                                         const std::optional<KeyframedPose>& aHere)
{
    if (aSent.motion != 4 || aTracked || !aHere || (aSent.place && SamePose({*aSent.place, aSent.parts}, *aHere)))
        return {};
    return aHere;
}

SettingStep AfterNew3D(uint32_t aMotion, bool aKeyframed, bool aDynamic, bool aTaken)
{
    if (aMotion != 4 || aTaken)
        return SettingStep::End;
    if (aKeyframed)
        return SettingStep::Hold;
    return aDynamic ? SettingStep::Free : SettingStep::Wait;
}

bool PlaceHere(const BodySetting& aSetting, const std::optional<KeyframedPose>& aHere)
{
    return aSetting.motion == 4 && aSetting.place && aHere && !SamePose({*aSetting.place, aSetting.parts}, *aHere);
}

StrandedStep NextStep(const StrandedItem& aItem, bool aHostHolds)
{
    if (aHostHolds)
        return StrandedStep::Stay;
    if (!SamePlace(aItem.lies, aItem.stood))
        return StrandedStep::Return;
    return aItem.gridLoaded.value_or(aItem.cellLoaded) ? StrandedStep::Free : StrandedStep::Stay;
}
} // namespace Coop

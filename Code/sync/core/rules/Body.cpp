#include <algorithm>
#include <cmath>
#include <core/rules/Location.h>
#include <core/rules/Body.h>
#include <core/ReferenceTypes.h>

namespace Coop
{
bool PlacedBody(SubjectId aObject)
{
    // Inventory also identifies a quest-created reference by its stable quest and alias, a save-created item by
    // the loaded image (ImageId) and a dropped one by its drop (DropId).
    const auto quest = static_cast<uint64_t>(aObject) >> 32;
    return aObject != SubjectId{} &&
           (ImageSubject(aObject) || SessionDrop(aObject) ||
            (quest ? quest < 0xFF000000 : aObject < SubjectId{0xFF000000}));
}

float Dot(BodyRotation aLeft, BodyRotation aRight)
{
    return aLeft.x * aRight.x + aLeft.y * aRight.y + aLeft.z * aRight.z + aLeft.w * aRight.w;
}

namespace
{
bool Finite(BodyVector aVector)
{
    return std::abs(aVector.x) < 1e7f && std::abs(aVector.y) < 1e7f && std::abs(aVector.z) < 1e7f;
}

bool UnitTurn(const BodyRotation& aTurn)
{
    return std::abs(std::sqrt(Dot(aTurn, aTurn)) - 1) < 0.001f;
}

bool ValidPart(const RigidPose& aPose)
{
    return Finite(aPose.position) && Finite(aPose.linear) && Finite(aPose.angular) && UnitTurn(aPose.rotation);
}
} // namespace

bool ValidSetting(const BodySetting& aSetting)
{
    const auto type = aSetting.motion;
    const auto finite = [](float a) { return std::isfinite(a); };
    if (aSetting.place && (type != 4 || !std::ranges::all_of(aSetting.place->position, finite) ||
                           !std::ranges::all_of(aSetting.place->rotation, finite)))
        return false;
    if (!aSetting.parts.empty() && (!aSetting.place || aSetting.parts.size() > 255 ||
                                    !std::ranges::all_of(aSetting.parts, [](const PartPlace& aPart) {
                                        return Finite(aPart.position) && UnitTurn(aPart.rotation);
                                    })))
        return false;
    return PlacedBody(aSetting.object) && ((type >= 1 && type <= 4) || type == 6);
}

bool SameCommand(const BodySetting& aLeft, const BodySetting& aRight)
{
    return aLeft.object == aRight.object && aLeft.motion == aRight.motion && aLeft.activate == aRight.activate;
}

bool ValidBody(const BodySample& aSample)
{
    const auto id = aSample.id;
    if (id.subject == SubjectId{} || !ValidLocation(aSample.root) || aSample.phase > BodyPhase::Standing ||
        (id.life == LifeId{}) != (aSample.phase == BodyPhase::Loose) ||
        (id.life == LifeId{} && !PlacedBody(id.subject)))
        return false;
    if (aSample.phase == BodyPhase::Standing)
        return aSample.parts.empty();
    return !aSample.parts.empty() && aSample.parts.size() <= 255 && std::ranges::all_of(aSample.parts, ValidPart);
}
BodyRotation Blend(BodyRotation a, BodyRotation b, float t)
{
    const float sign = Dot(a, b) < 0 ? -1.f : 1.f;
    const BodyRotation q{std::lerp(a.x, sign * b.x, t), std::lerp(a.y, sign * b.y, t),
                         std::lerp(a.z, sign * b.z, t), std::lerp(a.w, sign * b.w, t)};
    const float length = std::sqrt(Dot(q, q));
    return {q.x / length, q.y / length, q.z / length, q.w / length};
}
} // namespace Coop

#include <algorithm>
#include <cmath>
#include <core/rules/Location.h>
#include <core/rules/Body.h>
#include <core/rules/ImageSubject.h>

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

bool ValidSetting(const BodySetting& aSetting)
{
    const auto type = aSetting.motion;
    if (aSetting.place && (type != 4 || !std::ranges::all_of(aSetting.place->position, [](float a) { return std::isfinite(a); }) ||
                           !std::ranges::all_of(aSetting.place->rotation, [](float a) { return std::isfinite(a); })))
        return false;
    return PlacedBody(aSetting.object) && ((type >= 1 && type <= 4) || type == 6);
}

namespace
{
bool Finite(BodyVector aVector)
{
    return std::abs(aVector.x) < 1e7f && std::abs(aVector.y) < 1e7f && std::abs(aVector.z) < 1e7f;
}

bool ValidPart(const RigidPose& aPose)
{
    const auto& q = aPose.rotation;
    const auto norm = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
    return Finite(aPose.position) && Finite(aPose.linear) && Finite(aPose.angular) && std::abs(norm - 1) < 0.001f;
}
} // namespace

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
} // namespace Coop

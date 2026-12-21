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

namespace
{
bool Finite(BodyVector aVector);
bool UnitTurn(const BodyRotation& aTurn)
{
    const float norm = std::sqrt(aTurn.x * aTurn.x + aTurn.y * aTurn.y + aTurn.z * aTurn.z + aTurn.w * aTurn.w);
    return std::isfinite(norm) && std::abs(norm - 1) < 0.001f;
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
BodyRotation Blend(BodyRotation a, BodyRotation b, float t)
{
    const auto dot = [](BodyRotation l, BodyRotation r) { return l.x * r.x + l.y * r.y + l.z * r.z + l.w * r.w; };
    const float sign = dot(a, b) < 0 ? -1.f : 1.f;
    const BodyRotation q{std::lerp(a.x, sign * b.x, t), std::lerp(a.y, sign * b.y, t),
                         std::lerp(a.z, sign * b.z, t), std::lerp(a.w, sign * b.w, t)};
    const float length = std::sqrt(dot(q, q));
    return {q.x / length, q.y / length, q.z / length, q.w / length};
}
} // namespace Coop

#pragma once
#include <Values/BodyMotion.h>
#include <Wire/Quantize.h>
#include <cmath>

namespace Coop
{
// Only the two replaceable motion messages use this format. Claims, rests and save records use BodySample.
struct BodyPoint : BodySample
{
    BodyPoint() = default;
    BodyPoint(const BodySample& aSample) : BodySample(aSample) {}

    template <class T> void Fields(T& a) noexcept
    {
        a(id, action, tick, phase, root);
        if (phase == BodyPhase::Loose)
            a(Wire::List(parts, 255, MovingPart{}));
        else
            a(Wire::List(parts, 255));
    }

  private:
    struct MovingPart
    {
        // BodyFrame precision. An outlying component (including a nonfinite one) takes the exact vector path.
        template <size_t N, class T> static void Vector(T& a, BodyVector& v, float aScale) noexcept
        {
            constexpr auto half = 1 << (N - 1);
            const auto fits = [aScale](float x) { return x >= -half / aScale && x <= (half - 1) / aScale; };
            bool packed = fits(v.x) && fits(v.y) && fits(v.z);
            a(packed);
            if (packed)
                a(Wire::Fixed<N>(v.x, aScale), Wire::Fixed<N>(v.y, aScale), Wire::Fixed<N>(v.z, aScale));
            else
                a(v);
        }

        template <class T> void operator()(T& a, RigidPose& aPart) const noexcept
        {
            Vector<24>(a, aPart.position, 32.f);
            auto& q = aPart.rotation;
            // Never normalize a corrupt rotation into one the host would accept.
            bool unit = std::abs(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w - 1.f) < 0.001f;
            a(unit);
            if (unit)
            {
                glm::quat rotation(q.w, q.x, q.y, q.z);
                a(Wire::Rotation(rotation));
                if constexpr (T::kReading)
                    q = {rotation.x, rotation.y, rotation.z, rotation.w};
            }
            else
                a(q);
            Vector<16>(a, aPart.linear, 4.f);
            Vector<16>(a, aPart.angular, 512.f);
        }
    };
};
} // namespace Coop

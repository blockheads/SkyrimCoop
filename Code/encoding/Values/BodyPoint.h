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
    explicit BodyPoint(const BodySample& aSample) : BodySample(aSample) {}

    template <class T> void Fields(T& a) noexcept
    {
        a(id, action, tick, phase, root);
        if (phase == BodyPhase::Loose)
            a(Wire::List(parts, 255, MovingPart{}));
        else
            a(Wire::List(parts, 255));
    }

    [[nodiscard]] uint32_t PositionEscapes() const noexcept
    {
        if (phase != BodyPhase::Loose)
            return 0;
        uint32_t count{};
        for (const auto& part : parts)
            if (!Fits<24>(part.position, kPositionScale))
                ++count;
        return count;
    }

  private:
    static constexpr float kPositionScale = 32.f;
    // BodyFrame precision. An outlying component (including a nonfinite one) takes the exact vector path.
    template <size_t N> static bool Fits(const BodyVector& v, float aScale) noexcept
    {
        constexpr auto half = 1 << (N - 1);
        const auto fits = [aScale](float x) { return x >= -half / aScale && x <= (half - 1) / aScale; };
        return fits(v.x) && fits(v.y) && fits(v.z);
    }

    struct MovingPart
    {
        template <size_t N, class T> static void Vector(T& a, BodyVector& v, float aScale) noexcept
        {
            bool packed = Fits<N>(v, aScale);
            a(packed);
            if (packed)
                a(Wire::Fixed<N>(v.x, aScale), Wire::Fixed<N>(v.y, aScale), Wire::Fixed<N>(v.z, aScale));
            else
                a(v);
        }

        template <class T> void operator()(T& a, RigidPose& aPart) const noexcept
        {
            Vector<24>(a, aPart.position, kPositionScale);
            auto& q = aPart.rotation;
            // A single nonzero component fits exactly in one float. Keep invalid readings for rejection too.
            const auto components = (q.x != 0) + (q.y != 0) + (q.z != 0) + (q.w != 0);
            const auto norm = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
            bool packed = components > 1 && std::abs(norm - 1.f) < 0.001f;
            a(packed);
            if (packed)
            {
                glm::quat rotation(q.w, q.x, q.y, q.z);
                a(Wire::Rotation(rotation));
                if constexpr (T::kReading)
                    q = {rotation.x, rotation.y, rotation.z, rotation.w};
            }
            else
                a(Wire::Present(q.x, q.y, q.z, q.w));
            Vector<16>(a, aPart.linear, 4.f);
            Vector<16>(a, aPart.angular, 512.f);
        }
    };
};
} // namespace Coop

#pragma once

#include "Archive.h"

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

// Floats the wire carries in fewer bits, as fields (Archive.h): a value's steps decide what its receiver gets.
namespace Wire
{
// llround(aValue * aScale) over N bits, offset by half and clamped to them; NaN and infinity as 0.
template <size_t N> uint64_t FixedBits(float aValue, float aScale) noexcept
{
    constexpr int64_t cHalf = int64_t{1} << (N - 1);
    const int64_t cValue = std::isfinite(aValue) ? std::clamp<int64_t>(std::llround(aValue * aScale), -cHalf, cHalf - 1) : 0;
    return static_cast<uint64_t>(cValue + cHalf);
}
template <size_t N> float FromFixedBits(uint64_t aBits, float aScale) noexcept
{
    return static_cast<float>(static_cast<int64_t>(aBits) - (int64_t{1} << (N - 1))) / aScale;
}

// A float, or each component of a vector (glm's), in fixed point: FixedBits.
template <size_t N, class T> struct FixedField
{
    T& Value;
    float Scale;
};
template <size_t N, class T> FixedField<N, T> Fixed(T& aValue, float aScale) noexcept
{
    return {aValue, aScale};
}

template <size_t N, class T> void WriteValue(Buffer::Writer& aWriter, const FixedField<N, T>& acField) noexcept
{
    if constexpr (std::is_same_v<T, float>)
        aWriter.WriteBits(FixedBits<N>(acField.Value, acField.Scale), N);
    else
        for (int i = 0; i < acField.Value.length(); ++i)
            aWriter.WriteBits(FixedBits<N>(acField.Value[i], acField.Scale), N);
}
template <size_t N, class T> void ReadValue(Buffer::Reader& aReader, FixedField<N, T>& aField) noexcept
{
    const auto cOne = [&](float& aComponent) {
        uint64_t bits = 0;
        aReader.ReadBits(bits, N);
        aComponent = FromFixedBits<N>(bits, aField.Scale);
    };
    if constexpr (std::is_same_v<T, float>)
        cOne(aField.Value);
    else
        for (int i = 0; i < aField.Value.length(); ++i)
            cOne(aField.Value[i]);
}

// An angle (radians) in 2^N steps a turn, wrapped into [0, 2π) and rounded to the nearest: a decoded angle encodes
// to the same step again.
template <size_t N> uint64_t AngleBits(float aAngle) noexcept
{
    constexpr float cTurn = 2.f * std::numbers::pi_v<float>;
    aAngle = std::fmod(aAngle, cTurn);
    if (aAngle < 0.f)
        aAngle += cTurn;
    return static_cast<uint64_t>(std::lround(aAngle * (float(uint64_t{1} << N) / cTurn))) & LowBits(N);
}

template <size_t N> struct AngleField
{
    float& Value;
};
template <size_t N> AngleField<N> Angle(float& aValue) noexcept
{
    return {aValue};
}

template <size_t N> void WriteValue(Buffer::Writer& aWriter, const AngleField<N>& acField) noexcept
{
    aWriter.WriteBits(AngleBits<N>(acField.Value), N);
}
template <size_t N> void ReadValue(Buffer::Reader& aReader, AngleField<N>& aField) noexcept
{
    uint64_t bits = 0;
    aReader.ReadBits(bits, N);
    aField.Value = static_cast<float>(bits) * (1.0f / (float(uint64_t{1} << N) / (2.f * std::numbers::pi_v<float>)));
}

// A rotation in 32 bits, the smallest three: its largest component's index, then the other three over 10 bits each
// (within ±1/√2), the largest made positive.
struct RotationField
{
    glm::quat& Value;
};
inline RotationField Rotation(glm::quat& aValue) noexcept
{
    return {aValue};
}

namespace Detail
{
inline constexpr uint32_t kRotationBits = 10;
inline constexpr float kRotationRange = 0.70710678f;

inline uint32_t PackRotation(glm::quat aRotation) noexcept
{
    aRotation = glm::normalize(aRotation);
    const std::array cComponents{aRotation.x, aRotation.y, aRotation.z, aRotation.w};
    size_t largest = 0;
    for (size_t i = 1; i < cComponents.size(); ++i)
        if (std::abs(cComponents[i]) > std::abs(cComponents[largest]))
            largest = i;
    const float cSign = cComponents[largest] < 0.f ? -1.f : 1.f;
    constexpr uint32_t cMax = (1u << kRotationBits) - 1;
    auto packed = static_cast<uint32_t>(largest);
    uint32_t slot = 0;
    for (size_t i = 0; i < cComponents.size(); ++i)
    {
        if (i == largest)
            continue;
        const float cNormalized = (cSign * cComponents[i] / kRotationRange + 1.f) * 0.5f;
        const auto cValue = static_cast<uint32_t>(std::lround(std::clamp(cNormalized, 0.f, 1.f) * cMax));
        packed |= cValue << (2 + kRotationBits * slot++);
    }
    return packed;
}

inline glm::quat UnpackRotation(uint32_t aPacked) noexcept
{
    const size_t cLargest = aPacked & 3;
    constexpr uint32_t cMax = (1u << kRotationBits) - 1;
    std::array<float, 4> components{};
    float sum = 0.f;
    uint32_t slot = 0;
    for (size_t i = 0; i < components.size(); ++i)
    {
        if (i == cLargest)
            continue;
        const uint32_t cValue = (aPacked >> (2 + kRotationBits * slot++)) & cMax;
        components[i] = (static_cast<float>(cValue) / cMax * 2.f - 1.f) * kRotationRange;
        sum += components[i] * components[i];
    }
    components[cLargest] = std::sqrt(std::max(0.f, 1.f - sum));
    return glm::normalize(glm::quat(components[3], components[0], components[1], components[2]));
}
} // namespace Detail

inline void WriteValue(Buffer::Writer& aWriter, const RotationField& acField) noexcept
{
    aWriter.WriteBits(Detail::PackRotation(acField.Value), 32);
}
inline void ReadValue(Buffer::Reader& aReader, RotationField& aField) noexcept
{
    uint64_t bits = 0;
    aReader.ReadBits(bits, 32);
    aField.Value = Detail::UnpackRotation(static_cast<uint32_t>(bits));
}
} // namespace Wire

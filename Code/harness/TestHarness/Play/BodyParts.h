#pragma once

#include <TestHarness/Play/BodyReads.h>

struct bhkWorldObject;
struct NiPoint3;

namespace TestHarness::Bodies
{
// Copy the native values while the world is locked. Format a trace only when the caller drains it.
struct Part
{
    Point position{}, velocity{}, spin{};
    std::array<float, 4> rotation{};
    std::array<int, 2> counts{};
    std::array<float, 2> fastest{};
    int island{};
    uint32_t filter{};
    int motion{-1};
    bool inWorld{}, awake{};
    std::optional<Point> bone;

    [[nodiscard]] Json Write(bool aSleep) const;
};

Point Coordinates(const NiPoint3& aPoint);
Part ReadPart(const bhkWorldObject* apPart, bool aBone);
} // namespace TestHarness::Bodies

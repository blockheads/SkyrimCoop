#pragma once

struct MapMenu;
struct NiPoint3;
struct TESForm;

namespace Hooks
{
struct MapCallbacks
{
    bool (*pick)(const NiPoint3&, const TESForm&);
    bool (*remove)();
    void (*draw)(MapMenu&);
    void (*beforeCompass)();
    void (*afterCompass)(bool);
};

void SetMapCallbacks(MapCallbacks aCallbacks);
} // namespace Hooks

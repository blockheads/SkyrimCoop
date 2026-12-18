#pragma once

struct BSTempEffect;
struct TESForm;
struct TESObjectREFR;

namespace Hooks
{
struct WorldVisualCallbacks
{
    void (*play)(BSTempEffect*);
    void (*stop)(TESObjectREFR*, TESForm*);
    void (*clear)();
};

void SetWorldVisualCallbacks(WorldVisualCallbacks aCallbacks);
} // namespace Hooks

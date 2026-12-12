#pragma once

#include <cstdint>
#include <vector>

struct NiAVObject;
struct TESForm;
struct TESObjectREFR;

// The props an actor's graph shows (ANIO forms, Alvor's hammer): AnimationObjects (singleton 400328), filled by the
// graph's AnimObjLoad/AnimObjDraw triggers (42888/42889) and the save (43580). docs/re/systems/animation-objects.md.
namespace AnimationObjects
{
struct Held
{
    uint32_t AnimObject = 0; // the ANIO's form id
    bool Drawn = false;      // shown (AnimObjDraw), not only loaded
    bool operator==(const Held&) const noexcept = default;
};

// Drawn as Save (43579) writes it: the entry's visible (+0x20), or its attached model not hidden (Draw 43572 clears
// the model's kHidden and leaves +0x20 false once the model is attached).
[[nodiscard]] constexpr bool IsDrawn(bool aVisible, bool aAttached, uint32_t aModelFlags) noexcept
{
    return aVisible || (aAttached && (aModelFlags & 1) == 0);
}

// What the reference holds now.
[[nodiscard]] std::vector<Held> Of(const TESObjectREFR& acRef) noexcept;

// Queue detachment using the prop's own unload event. The event can remove several matching props.
void Unload(const TESObjectREFR& aRef, uint32_t aForm) noexcept;

// Holds one as the save's load does (43580): Load (43571), then Draw (43572) if drawn. No-op if already held.
void Hold(const TESObjectREFR& aRef, const Held& acHeld) noexcept;
} // namespace AnimationObjects

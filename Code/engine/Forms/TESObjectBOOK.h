#pragma once
#include <Forms/TESBoundObject.h>
#include <cstddef>

struct SpellItem;

// TESObjectBOOK::Read (17842). Clearing the lesson flags leaves the skill number in place.
struct TESObjectBOOK : TESBoundObject
{
    static constexpr uint8_t kSkill = 1, kSpell = 4, kRead = 8;
    std::byte components[0x110 - sizeof(TESBoundObject)]{};
    uint8_t flags{};
    uint8_t type{};
    std::byte pad112[6]{};
    union
    {
        uint32_t skill{};
        SpellItem* spell;
    };
};
static_assert(offsetof(TESObjectBOOK, flags) == 0x110);
static_assert(offsetof(TESObjectBOOK, skill) == 0x118);

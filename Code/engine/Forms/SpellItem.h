#pragma once

#include <Forms/MagicItem.h>

#include <Components/BGSEquipType.h>
#include <Components/BGSMenuDisplayObject.h>
#include <Components/TESDescription.h>

// SpellItem::GetSkillUsageData (11495), consumed by ActiveEffect 34100.
struct SpellSkillUsage
{
    EffectItem* item{};
    int32_t skill{-1};
    float amount{};
    bool byEffect{};
};
static_assert(offsetof(SpellSkillUsage, skill) == 8 && offsetof(SpellSkillUsage, amount) == 12 &&
              offsetof(SpellSkillUsage, byEffect) == 16 && sizeof(SpellSkillUsage) == 24);

struct SpellItem : MagicItem
{
    enum class SpellFlag
    {
        kNone = 0,
        kCostOverride = 1 << 0,
        kFoodItem = 1 << 1,
        kExtendDuration = 1 << 3,
        kPCStartSpell = 1 << 17,
        kInstantCast = 1 << 18,
        kIgnoreLOSCheck = 1 << 19,
        kIgnoreResistance = 1 << 20,
        kNoAbsorb = 1 << 21,
        kNoDualCastMods = 1 << 23
    };

    BGSEquipType equipType;
    BGSMenuDisplayObject menuDisplayObject;
    TESDescription description;
    uint32_t unk6C[3];
    float castTime;
    MagicSystem::CastingType eCastingType;
    MagicSystem::Delivery eDelivery;
    // more stuff
};

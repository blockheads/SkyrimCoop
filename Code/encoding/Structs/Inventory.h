#pragma once

#include <Wire/Archive.h>

#include <Structs/MagicEquipment.h>

#include <string>
#include <vector>

struct Inventory
{
    struct EffectItem
    {
        float Magnitude{};
        int32_t Area{};
        int32_t Duration{};
        float RawCost{};
        GameId EffectId;

        bool operator==(const EffectItem&) const noexcept = default;
        template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Magnitude, Area, Duration, RawCost, EffectId); }
    };

    struct EnchantmentData
    {
        bool IsWeapon{};
        std::vector<EffectItem> Effects;

        bool operator==(const EnchantmentData&) const noexcept = default;
    };

    struct Entry
    {
        GameId BaseId;
        int32_t Count{};

        float ExtraCharge{};

        GameId ExtraEnchantId;
        uint16_t ExtraEnchantCharge{};
        EnchantmentData EnchantData{};

        float ExtraHealth{};

        GameId ExtraPoisonId;
        uint32_t ExtraPoisonCount{};

        int32_t ExtraSoulLevel{};

        std::string ExtraName; // a player's name for it (ExtraTextDisplayData, custom), no temper suffix
        GameId ExtraOwner; // its ExtraOwnership (an NPC or a faction): another's makes it stolen

        bool ExtraEnchantRemoveUnequip{};
        bool ExtraWorn{};
        bool ExtraWornLeft{};
        bool IsQuestItem{};

        // A character co-save's version from which a stack has its owner (Wire::ReadArchive::Version).
        static constexpr uint32_t kOwnerSince = 4;

        bool operator==(const Entry& acRhs) const noexcept { return BaseId == acRhs.BaseId && Count == acRhs.Count && IsExtraDataEquals(acRhs); }
        template <class TArchive> void Fields(TArchive& aArchive) noexcept
        {
            aArchive(BaseId, Count, ExtraCharge, ExtraEnchantId, ExtraEnchantCharge, Wire::List(EnchantData.Effects, 256), ExtraHealth, ExtraPoisonId,
                     ExtraPoisonCount, ExtraSoulLevel, EnchantData.IsWeapon, ExtraEnchantRemoveUnequip, ExtraWorn, ExtraWornLeft, IsQuestItem, ExtraName);
            if (aArchive.Version >= kOwnerSince)
                aArchive(ExtraOwner);
        }

        [[nodiscard]] bool ContainsExtraData() const noexcept { return !IsExtraDataEquals(Entry{}); }

        [[nodiscard]] bool CanBeMerged(const Entry& acRhs) const noexcept { return BaseId == acRhs.BaseId && IsExtraDataEquals(acRhs); }

        [[nodiscard]] bool IsExtraDataEquals(const Entry& acRhs) const noexcept
        {
            // TODO: the whole server side state thing is very flawed
            // since many of these things can and will change, like poison id or charge
            // or the fact that the enchant id can be temp
            return ExtraCharge == acRhs.ExtraCharge && IsSameEnchantment(acRhs) && ExtraEnchantCharge == acRhs.ExtraEnchantCharge && ExtraEnchantRemoveUnequip == acRhs.ExtraEnchantRemoveUnequip && ExtraHealth == acRhs.ExtraHealth && ExtraPoisonId == acRhs.ExtraPoisonId &&
                   ExtraPoisonCount == acRhs.ExtraPoisonCount && ExtraSoulLevel == acRhs.ExtraSoulLevel && ExtraName == acRhs.ExtraName && ExtraOwner == acRhs.ExtraOwner && ExtraWorn == acRhs.ExtraWorn && ExtraWornLeft == acRhs.ExtraWornLeft && IsQuestItem == acRhs.IsQuestItem;
        }

        [[nodiscard]] bool IsWorn() const noexcept { return ExtraWorn || ExtraWornLeft; }

        // A player-made enchantment is each game's own form (a created id): the same effects are the same one.
        [[nodiscard]] bool IsSameEnchantment(const Entry& acRhs) const noexcept
        {
            constexpr uint32_t cCreated = 0xFFFFFFFF;
            if (ExtraEnchantId.ModId == cCreated && acRhs.ExtraEnchantId.ModId == cCreated)
                return EnchantData == acRhs.EnchantData;
            return ExtraEnchantId == acRhs.ExtraEnchantId;
        }
    };

    std::vector<Entry> Entries;
    MagicEquipment CurrentMagicEquipment{};

    // The same stacks (its hands' spells aside).
    bool operator==(const Inventory& acRhs) const noexcept { return Entries == acRhs.Entries; }
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Wire::List(Entries, 0xFFFF), CurrentMagicEquipment); }
};

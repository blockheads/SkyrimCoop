#pragma once

#include <Primitives.h>

struct TESObjectREFR;
struct TESForm;

enum class ExtraDataType : uint32_t
{
    None = 0,
    ContainerChanges = 0x15,
    Worn = 0x16,
    WornLeft = 0x17,
    Package = 0x19, // CommonLibSSE-NG ExtraPackage: the form package beneath a runtime procedure
    ReferenceHandle = 0x1C,
    Ownership = 0x21,
    Count = 0x24,
    Health = 0x25,
    Charge = 0x28,
    Lock = 0x2A,
    Teleport = 0x2B,
    LeveledCreature = 0x2D,
    LeveledItem = 0x2E,
    MagicCaster = 0x31, // TESObjectREFR::GetMagicCaster, 19710
    CannotWear = 0x3D,
    Poison = 0x3E,
    Hotkey = 0x49, // a favorited stack and its number key (ExtraHotkey)
    ObjectHealth = 0x55, // a destructible's health (ExtraObjectHealth)
    ModelSwap = 0x58,    // a model in place of its base's: a destructible's stage model (SetModelSwap 11967)
    Faction = 0x5B,
    OpenCloseActivateRef = 0x68,
    PackageData = 0x6C, // ExtraPackageData: ExtraPackage's package data; saved only with ExtraPackage beside it (42528)
    AliasInstanceArray = 0x88,
    PromotedRef = 0x8C, // ExtraPromotedRef: the owners holding the reference persistent (15330, 12059)
    OutfitItem = 0x8E,
    LeveledItemBase = 0x90, // XLIB on a placed reference, read by PickLeveledBase 20232
    TextDisplayData = 0x99,
    Enchantment = 0x9B,
    Soul = 0x9C,
    Flags = 0xA0,       // ExtraFlags
    RefrPath = 0xA1,    // a TranslateTo path (ExtraRefrPath, 56237): the cell moves it each frame (18898)
    Interaction = 0xA9, // a mount's rider and a rider's mount (ExtraInteraction)
};

struct BSExtraData
{
    static constexpr auto eExtraData = ExtraDataType::None;

    virtual ~BSExtraData() = 0;
    [[nodiscard]] virtual ExtraDataType GetType() const noexcept = 0;

    BSExtraData* next{};
};

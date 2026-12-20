#pragma once
#include <atomic>
#include <cstdint>
#include <memory>

struct Actor;
struct EquipManager;
struct ExtraDataList;
struct FxDelegateArgs;
struct TESBoundObject;
struct TESObjectREFR;
enum class ITEM_REMOVE_REASON;

namespace Hooks
{
using ClearEquipment = void (*)(EquipManager*, Actor*);
using PayGold = uintptr_t (*)(TESObjectREFR*, TESObjectREFR*, uint32_t);

enum class PaymentCaller : uint8_t
{
    Fine,
    Training
};

struct LootCall
{
    bool skip{};
    uint32_t form{};
    bool publish{}; // The host's roll of a placed container, for every game.
    std::shared_ptr<const void> scope; // Reader identity only. No engine reference survives the call.
};

struct HolderCallbacks
{
    bool (*active)(){};
    void (*reader)(bool aBegin){};
    void (*opened)(uint32_t aHandle, bool aShop){};
    bool (*barter)(const FxDelegateArgs&){};
    uintptr_t (*payment)(TESObjectREFR*, TESObjectREFR*, uint32_t, PaymentCaller, PayGold){};
    bool (*move)(const TESObjectREFR*, const TESObjectREFR*, const TESBoundObject*, ExtraDataList*, int32_t,
                 ITEM_REMOVE_REASON){};
    void (*removed)(uint32_t aOwner, uint32_t aItem){};
    std::shared_ptr<std::atomic<bool>> (*outfit)(const Actor*){};
    bool (*holds)(const TESObjectREFR&, const TESBoundObject*, const ExtraDataList*){};
    void (*unequipAll)(EquipManager&, Actor&, ClearEquipment){};
    LootCall (*initialize)(const TESObjectREFR*){};
    bool (*leveled)(const TESObjectREFR*){};
    LootCall (*death)(const Actor*){};
    void (*rolled)(uint32_t aForm, bool aPublish, const std::shared_ptr<const void>& aScope){};
    bool (*transfer)(uint32_t aHandle){};
};

void SetHolderCallbacks(HolderCallbacks aCallbacks);
} // namespace Hooks

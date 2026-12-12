#pragma once
#include <atomic>
#include <cstdint>
#include <memory>

struct Actor;
struct ExtraDataList;
struct FxDelegateArgs;
struct TESBoundObject;
struct TESObjectREFR;
enum class ITEM_REMOVE_REASON;

namespace Hooks
{
using PayGold = uintptr_t (*)(TESObjectREFR*, TESObjectREFR*, uint32_t);
struct HolderCallbacks
{
    bool (*active)(){};
    void (*reader)(bool aBegin){};
    void (*opened)(uint32_t aHandle, bool aShop){};
    bool (*barter)(const FxDelegateArgs&){};
    uintptr_t (*payment)(TESObjectREFR*, TESObjectREFR*, uint32_t, const void*, PayGold){};
    bool (*move)(const TESObjectREFR*, const TESObjectREFR*, const TESBoundObject*, ExtraDataList*, int32_t,
                 ITEM_REMOVE_REASON){};
    std::shared_ptr<std::atomic<bool>> (*outfit)(const Actor*){};
};

void SetHolderCallbacks(HolderCallbacks aCallbacks);
} // namespace Hooks

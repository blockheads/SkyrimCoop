#pragma once
#include <cstdint>

struct ExtraDataList;
struct TESBoundObject;
struct TESObjectREFR;
enum class ITEM_REMOVE_REASON;

namespace Hooks
{
struct HolderCallbacks
{
    bool (*active)(){};
    void (*reader)(bool aBegin){};
    void (*opened)(uint32_t aHandle){};
    bool (*move)(const TESObjectREFR*, const TESObjectREFR*, const TESBoundObject*, ExtraDataList*, int32_t,
                 ITEM_REMOVE_REASON){};
};

void SetHolderCallbacks(HolderCallbacks aCallbacks);
void InstallHolderHooks();
} // namespace Hooks

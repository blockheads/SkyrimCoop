#pragma once

#include "ExtraData/ExtraData.h"

struct BGSBaseAlias;
struct TESQuest;

// One alias a reference fills (CommonLibSSE-NG BGSRefAliasInstanceData); 12720 hands each visitor its alias.
struct AliasInstance
{
    TESQuest* quest;         // 00
    BGSBaseAlias* alias;     // 08
    void* instancedPackages; // 10
};
static_assert(offsetof(AliasInstance, alias) == 0x8);

// The quest aliases a reference or stack fills (CommonLibSSE-NG ExtraAliasInstanceArray): {quest, alias, data}*.
struct ExtraAliasInstanceArray : BSExtraData
{
    static constexpr auto eExtraData = ExtraDataType::AliasInstanceArray;

    GameArray<AliasInstance*> aliases; // 10
    mutable BSReadWriteLock lock{};    // 28, written by 12719 and 12728
};

static_assert(offsetof(ExtraAliasInstanceArray, aliases) == 0x10);
static_assert(offsetof(ExtraAliasInstanceArray, aliases.length) == 0x20);
static_assert(offsetof(ExtraAliasInstanceArray, lock) == 0x28);
static_assert(sizeof(ExtraAliasInstanceArray) == 0x30);

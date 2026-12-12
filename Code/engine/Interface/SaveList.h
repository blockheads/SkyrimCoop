#pragma once

#include <Interface/FxDelegateArgs.h>

// 52893 prepares the Journal's rows. 52894 fills them while a batch is pending.
struct UISaveLoadManager
{
    uint8_t pad00[0x30];
    GFxValue entryList;
    uint8_t pad48[0x19];
    bool batchPending;
};
static_assert(offsetof(UISaveLoadManager, entryList) == 0x30);
static_assert(offsetof(UISaveLoadManager, batchPending) == 0x61);

// The functor FillCharacterList (52890) hands PushCharacterRows (52917).
struct CharacterRows
{
    void* movie;
    GFxValue* row;
    GFxValue* id;
    GFxValue* flags;
    UISaveLoadManager* manager;
};
static_assert(offsetof(CharacterRows, manager) == 0x20);

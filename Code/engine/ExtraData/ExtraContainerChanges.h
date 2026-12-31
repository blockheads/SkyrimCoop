#pragma once

#include "ExtraData/ExtraDataList.h"

struct BGSLoadFormBuffer;
struct BGSSaveFormBuffer;
struct TESObjectREFR;
struct TESForm;

struct ExtraContainerChanges : BSExtraData
{
    static constexpr auto eExtraData = ExtraDataType::ContainerChanges;

    struct Entry
    {
        // The stack holding its ExtraHotkey (InventoryEntryData::GetFavoriteExtraList 15998), null when none.
        ExtraDataList* GetFavoriteList() noexcept;
        // Its stacks that differ from the plain item.
        [[nodiscard]] const GameList<ExtraDataList>& Lists() const noexcept { return OrEmpty(dataList); }
        // Some of it was rolled from a leveled entry.
        [[nodiscard]] bool Rolled() const noexcept;

        TESForm* form;
        GameList<ExtraDataList>* dataList;
        int32_t count;
        uint8_t pad[8];
    };

    struct Data
    {
        // Favorites the stack (apList, or one of the entry's split off), as the item menus do (InventoryChanges::SetFavorite 16098).
        void SetFavorite(Entry* apEntry, ExtraDataList* apList) noexcept;

        GameList<Entry>* entries;
        TESObjectREFR* parent;
        float totalWeight;
        float armorWeight; // init to -1.0, maybe weight
        uint16_t unk18;    // Maybe count ? init to 0
    };

    Data* data;
};

#pragma once

#include "ExtraData/ExtraData.h"

struct TESFaction;

struct ExtraFactionChanges : BSExtraData
{
    static constexpr auto eExtraData = ExtraDataType::Faction;

    ~ExtraFactionChanges() override;

    struct Entry
    {
        TESFaction* faction;
        int8_t rank;
    };

    GameArray<Entry> entries;
};

static_assert(sizeof(ExtraFactionChanges::Entry) == 0x10);
static_assert(offsetof(ExtraFactionChanges, entries) == 0x10);

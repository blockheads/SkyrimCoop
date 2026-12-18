#pragma once

#include <BSCore/BSTHashMap.h>
#include <Primitives.h>
#include <VersionDb.h>
#include <cstddef>
#include <cstdint>

struct TESForm;

// Every loaded form by id: gFormMap (400507) and gFormMapLock (400517), as LookupFormByID (14617) reads them.
struct FormTable
{
    using Map = creation::BSTHashMap<uint32_t, TESForm*>;

    // Null before the data handler builds it. Walk it only under Lock() for read.
    [[nodiscard]] static const Map* Get() noexcept
    {
        POINTER_SKYRIMSE(Map*, s_map, 400507);
        return *s_map;
    }
    [[nodiscard]] static BSReadWriteLock& Lock() noexcept
    {
        POINTER_SKYRIMSE(BSReadWriteLock, s_lock, 400517);
        return *s_lock;
    }
};
static_assert(sizeof(FormTable::Map::Entry) == 0x18 && offsetof(FormTable::Map::Entry, value) == 0x8 &&
              offsetof(FormTable::Map::Entry, next) == 0x10);

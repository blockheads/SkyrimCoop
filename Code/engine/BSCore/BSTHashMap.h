#pragma once

#include <cstddef>
#include <cstdint>

namespace creation
{
// The engine's hash map, read only: its layout (CommonLibSSE's BSTHashMap) and a walk over its used slots.
template <class Key, class Value> struct BSTHashMap
{
    struct Entry
    {
        Key key;
        Value value;
        Entry* next; // null: the slot is free
    };

    // The caller supplies the engine hash for this key type and holds the table's lock.
    [[nodiscard]] const Entry* Find(const Key& aKey, uint32_t aHash) const noexcept
    {
        if (!entries || !capacity)
            return nullptr;
        const auto* entry = &entries[aHash & (capacity - 1)];
        for (auto left = capacity; left && entry && entry != sentinel && entry->next; --left)
        {
            if (entry->key == aKey)
                return entry;
            entry = entry->next;
        }
        return nullptr;
    }

    struct Iterator
    {
        Entry* pEntry;
        Entry* pEnd;

        Entry& operator*() const noexcept { return *pEntry; }
        Iterator& operator++() noexcept
        {
            do
                ++pEntry;
            while (pEntry < pEnd && !pEntry->next);
            return *this;
        }
        bool operator!=(const Iterator& acOther) const noexcept { return pEntry != acOther.pEntry; }
    };

    [[nodiscard]] Iterator begin() const noexcept
    {
        Iterator it{entries, end().pEntry};
        if (it.pEntry < it.pEnd && !it.pEntry->next)
            ++it;
        return it;
    }
    [[nodiscard]] Iterator end() const noexcept
    {
        Entry* pEnd = entries ? entries + capacity : nullptr;
        return {pEnd, pEnd};
    }

    uint64_t pad00;
    uint32_t pad08;
    uint32_t capacity;    // 0C: slots, a power of 2
    uint32_t freeCount;   // 10
    uint32_t lastFree;    // 14
    const void* sentinel; // 18
    uint64_t pad20;
    Entry* entries;       // 28
};
using BSTHashMapOfIds = BSTHashMap<uint32_t, void*>;
static_assert(sizeof(BSTHashMapOfIds) == 0x30 && offsetof(BSTHashMapOfIds, capacity) == 0xC && offsetof(BSTHashMapOfIds, entries) == 0x28);
} // namespace creation

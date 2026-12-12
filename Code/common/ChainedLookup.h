#pragma once
#include <cstdint>

namespace Coop
{
// A power-of-two table with chains inside its storage. Null next marks a free slot,
// even if the key is still present. The sentinel ends a live chain.
template <class Entry, class Key>
[[nodiscard]] const Entry* FindInBucket(const Entry* apEntries, uint32_t aCapacity, const void* apEnd,
                                        const Key& aKey, uint32_t aHash) noexcept
{
    if (!apEntries || !aCapacity)
        return nullptr;
    const auto* entry = &apEntries[aHash & (aCapacity - 1)];
    for (auto left = aCapacity; left && entry && entry != apEnd && entry->next; --left)
    {
        if (entry->key == aKey)
            return entry;
        entry = entry->next;
    }
    return nullptr;
}
} // namespace Coop

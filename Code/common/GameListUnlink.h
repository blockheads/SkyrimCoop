#pragma once

#include <cstddef>

// Unlinks a GameList's nodes whose data matches, as 16136 does (0x14023e21b), each node to aFree (not its data).
// How many were taken.
// NOLINTNEXTLINE(cppcoreguidelines-missing-std-forward): called more than once, so never forwarded
template <class TList, class TMatch, class TFree> size_t UnlinkIf(TList& aList, TMatch&& aMatch, TFree&& aFree) noexcept
{
    size_t taken = 0;
    auto* pHead = &aList.entry;
    while (pHead->data && aMatch(pHead->data))
    {
        ++taken;
        if (auto* pNext = pHead->next)
        {
            *pHead = *pNext;
            aFree(pNext);
        }
        else
            pHead->data = nullptr;
    }
    for (auto* pPrevious = pHead; pPrevious && pPrevious->data && pPrevious->next;)
    {
        auto* pNode = pPrevious->next;
        if (pNode->data && aMatch(pNode->data))
        {
            pPrevious->next = pNode->next;
            aFree(pNode);
            ++taken;
        }
        else
            pPrevious = pNode;
    }
    return taken;
}

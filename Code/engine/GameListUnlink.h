#pragma once

#include <cstddef>

// Takes the nodes whose data matches out of an engine list (BSSimpleList), as the engine does (16136 at 0x14023e21b):
// the head takes its next node's place, any other node is unlinked; each node taken goes to aFree. The data is not
// freed. How many were taken. TList: a GameList (its head node `entry`: data, next).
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

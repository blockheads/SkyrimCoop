#pragma once
// Unequipping everything worn (common/WornStacks.h) against a model of the engine's inventory list: removing the
// list's first entry copies the second node into the head and frees the second node (16067, 0x1402329A3).
#include <common/WornStacks.h>

#include <algorithm>
#include <deque>
#include <vector>

namespace Coop::Tests::Worn
{
struct FakeList
{
    bool Worn = true;
    bool Left = false;
};

struct FakeEntry
{
    int Item = 0;
    std::vector<FakeList*> Lists;
    int CountDelta = 0; // 0: the item is the base container's, its entry only holds the worn list
};

struct Node
{
    FakeEntry* pEntry = nullptr;
    Node* pNext = nullptr;
    bool Freed = false;
};

using Stack = WornStacks::Stack<FakeEntry, FakeList>;

struct FakeChanges
{
    std::deque<Node> Nodes;
    std::deque<FakeEntry> Entries;
    std::deque<FakeList> Lists;
    Node* pHead = nullptr;
    int FreedReads = 0;
    int Unequips = 0;

    void Add(int aItem, int aCountDelta)
    {
        auto& entry = Entries.emplace_back(FakeEntry{aItem, {&Lists.emplace_back()}, aCountDelta});
        auto& node = Nodes.emplace_back(Node{&entry});
        if (!pHead)
            pHead = &node;
        else
        {
            Node* pLast = pHead;
            while (pLast->pNext)
                pLast = pLast->pNext;
            pLast->pNext = &node;
        }
    }

    const Node& Read(const Node* apNode)
    {
        FreedReads += apNode->Freed;
        return *apNode;
    }

    // 16067: the worn extra goes, an empty list goes, and an entry with no list and no count delta leaves the list.
    void Unequip(FakeEntry* apEntry, FakeList* apList)
    {
        ++Unequips;
        apList->Worn = false;
        std::erase(apEntry->Lists, apList);
        if (!apEntry->Lists.empty() || apEntry->CountDelta != 0)
            return;
        if (pHead->pEntry == apEntry)
        {
            if (Node* pSecond = pHead->pNext)
            {
                pHead->pEntry = pSecond->pEntry;
                pHead->pNext = pSecond->pNext;
                pSecond->Freed = true;
            }
            else
                pHead->pEntry = nullptr;
            return;
        }
        for (Node* pPrevious = pHead; pPrevious->pNext; pPrevious = pPrevious->pNext)
            if (pPrevious->pNext->pEntry == apEntry)
            {
                pPrevious->pNext->Freed = true;
                pPrevious->pNext = pPrevious->pNext->pNext;
                return;
            }
    }

    // VisitWornItems (16096) with UnequipAllVisitor: the next node is taken before the visit.
    void EngineUnequipAll()
    {
        for (const Node* pNode = pHead; pNode;)
        {
            const Node& cNode = Read(pNode);
            if (!cNode.pEntry)
                break;
            pNode = cNode.pNext;
            for (FakeList* pList : std::vector(cNode.pEntry->Lists))
                if (pList->Worn)
                    Unequip(cNode.pEntry, pList);
        }
    }

    std::vector<Stack> Worn()
    {
        std::vector<Stack> worn;
        for (const Node* pNode = pHead; pNode && Read(pNode).pEntry; pNode = pNode->pNext)
            for (FakeList* pList : pNode->pEntry->Lists)
                if (pList->Worn)
                    worn.push_back({pNode->pEntry, pList, pList->Left, 1});
        return worn;
    }
};
} // namespace Coop::Tests::Worn

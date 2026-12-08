#include "Misc/MenuTopicManager.h"

#include <Forms/TESTopic.h>
#include <Memory.h>
#include <dialogue/DialogueMenuPolicy.h>
#include <TESObjectREFR.h>
#include <VersionDb.h>
#include <Functions/Forms.h>
#include <Functions/Misc.h>

namespace
{
// Holds the manager's critical section for a scope (re-entrant on one thread, as a Windows critical section is).
struct ListLock
{
    explicit ListLock(CRITICAL_SECTION& aSection) noexcept : m_section(aSection) { EnterCriticalSection(&m_section); }
    ~ListLock() { LeaveCriticalSection(&m_section); }
    NO_COPY_MOVE(ListLock);

    CRITICAL_SECTION& m_section;
};
} // namespace

MenuTopicManager* MenuTopicManager::Get() noexcept
{
    POINTER_SKYRIMSE(MenuTopicManager*, s_singleton, 401099);
    return *s_singleton.Get();
}

MenuTopicManager::Entry* MenuTopicManager::FirstOptionNode() noexcept
{
    if (!dialogueList)
        return nullptr;
    // The head node is the list's own; it holds the greeting, not an option, when skipHeadResponse is set.
    Entry* pHead = &dialogueList->entry;
    return skipHeadResponse ? pHead->next : pHead;
}

std::vector<MenuTopicManager::Dialogue*> MenuTopicManager::Options() noexcept
{
    std::vector<Dialogue*> options;
    const ListLock lock(criticalSection);
    for (const Entry* pNode = FirstOptionNode(); pNode; pNode = pNode->next)
        if (pNode->data)
            options.push_back(pNode->data);
    return options;
}

bool MenuTopicManager::HasOptions() noexcept
{
    ENGINE_FUNCTION(s_firstOption, 35267);
    const ListLock lock(criticalSection);
    // 35267 moves selectedResponseNode, where the next build takes choices from: asked here, it moves nothing.
    return DialogueMenuPolicy::AskKeepingPicked(selectedResponseNode, [this] { return s_firstOption.Get()(this, false); });
}

void MenuTopicManager::Pick(uint32_t aIndex) noexcept
{
    ENGINE_FUNCTION(s_selectDialogue, 35269);
    ENGINE_FUNCTION(s_saySelected, 35283);
    const ListLock lock(criticalSection);
    s_selectDialogue.Get()(this, aIndex);
    s_saySelected.Get()(this, false, false);
}

void MenuTopicManager::SkipLine() noexcept
{
    ENGINE_FUNCTION(s_skipLine, 35290);
    const ListLock lock(criticalSection);
    s_skipLine.Get()(this);
}

void MenuTopicManager::Clear() noexcept
{
    ENGINE_FUNCTION(s_clear, 35274);
    s_clear.Get()(this);
}

MenuTopicManager::Dialogue* MenuTopicManager::BuildOption(TESTopic* apTopic, TESTopicInfo* apInfo) noexcept
{
    ENGINE_FUNCTION(s_construct, 35254);
    if (!apTopic || !apInfo)
        return nullptr;
    auto* pOption = static_cast<Dialogue*>(Memory::Allocate(sizeof(Dialogue)));
    if (!pOption)
        return nullptr;
    s_construct.Get()(pOption, apTopic->ownerQuest, apTopic, apInfo, TESObjectREFR::GetByHandle(speaker), false);

    // As AddTopic after the constructor: the first response is said first; an option with none is dropped.
    pOption->currentResponse = &pOption->responses.entry;
    if (!pOption->responses.entry.data)
    {
        Destroy(pOption);
        return nullptr;
    }
    return pOption;
}

void MenuTopicManager::SetOptions(const std::vector<Dialogue*>& acOptions) noexcept
{
    std::vector<Dialogue*> dropped;
    {
        const ListLock lock(criticalSection);
        if (dialogueList)
            Relink(acOptions, dropped);
        else
            dropped = acOptions;
    }
    // Outside the lock: the engine's destructor.
    for (Dialogue* pOption : dropped)
        Destroy(pOption);
}

void MenuTopicManager::Relink(const std::vector<Dialogue*>& acOptions, std::vector<Dialogue*>& aDropped) noexcept
{
    Entry* pHead = &dialogueList->entry;
    // A picked option is picked again in its new node; a picked greeting head stays as it is.
    const bool cOptionPicked = selectedResponseNode && !(selectedResponseNode == pHead && skipHeadResponse);
    const Dialogue* pPicked = cOptionPicked ? selectedResponseNode->data : nullptr;
    if (cOptionPicked)
        selectedResponseNode = nullptr;

    // Empty the list: drop the options no longer wanted, free the nodes but the head (the list's own).
    for (Entry* pNode = FirstOptionNode(); pNode;)
    {
        Entry* pNext = pNode->next;
        if (pNode->data && std::ranges::find(acOptions, pNode->data) == acOptions.end())
            aDropped.push_back(pNode->data);
        if (pNode == pHead)
            *pHead = {};
        else
            Memory::Free(pNode);
        pNode = pNext;
    }
    pHead->next = nullptr;

    // Chain the options after the head, or from it when it is not the greeting's.
    Entry* pLast = skipHeadResponse ? pHead : nullptr;
    for (Dialogue* pOption : acOptions)
    {
        Entry* pNode = pLast ? NewNode(pOption) : pHead;
        if (!pNode)
        {
            aDropped.push_back(pOption);
            continue;
        }
        pNode->data = pOption;
        if (pLast)
            pLast->next = pNode;
        pLast = pNode;
        if (pPicked && pOption == pPicked)
            selectedResponseNode = pNode;
    }
}

MenuTopicManager::Entry* MenuTopicManager::NewNode(Dialogue* apOption) noexcept
{
    // A node as the engine's: 16 bytes on the game's heap.
    auto* pNode = static_cast<Entry*>(Memory::Allocate(sizeof(Entry)));
    if (pNode)
        *pNode = {apOption, nullptr};
    return pNode;
}

void MenuTopicManager::Destroy(Dialogue* apOption) noexcept
{
    ENGINE_FUNCTION(s_destroy, 35319);
    if (apOption)
        s_destroy.Get()(apOption, true);
}

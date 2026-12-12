#include <Interface/Menus/MessageBoxMenu.h>

#include <BSCore/BSSpinLock.h>
#include <Interface/IMenu.h>
#include <Interface/UI.h>
#include <mutex>
#include <VersionDb.h>
#include <Functions/Core.h>

namespace MessageBoxes
{
namespace
{
// The box queue (BSTArray<MessageBoxData*>, the shown box last) and its lock (CommonLibSSE-NG GetQueue, GetQueueLock).
struct Queue
{
    MessageBoxData** pData; // 00
    uint32_t capacity;      // 08
    uint32_t pad0C;
    uint32_t size; // 10
};
static_assert(offsetof(Queue, size) == 0x10);

POINTER_SKYRIMSE(Queue, s_queue, 406362);
POINTER_SKYRIMSE(BSSpinLock, s_queueLock, 406365);
POINTER_SKYRIMSE(void, s_scriptCallbackVtable, 217737);

struct BoxMenu : IMenu
{
    bool showing{};
};
static_assert(offsetof(BoxMenu, showing) == 0x30);

// RemoveMessageFromQueue (52284): out of the queue (it takes the lock), and destroyed.
ENGINE_FUNCTION(s_remove, 52284);

// The queued box whose callback is Message.Show's for aStackId; its callback held.
MessageBoxData* FindForStack(uint32_t aStackId, bool& aLast) noexcept
{
    const Queue* pQueue = s_queue.Get();
    BSSpinLock* pLock = s_queueLock.Get();
    if (!pQueue || !pLock)
        return nullptr;
    pLock->Lock();
    MessageBoxData* pFound = nullptr;
    for (uint32_t i = 0; i < pQueue->size && !pFound; ++i)
    {
        MessageBoxData* pData = pQueue->pData[i];
        auto* pCallback = pData ? pData->pCallback : nullptr;
        if (FromStack(pCallback, aStackId))
        {
            pFound = pData;
            aLast = pQueue->size == 1;
            _InterlockedIncrement(reinterpret_cast<volatile long*>(&pCallback->refCount));
        }
    }
    pLock->Unlock();
    return pFound;
}
} // namespace

bool FromStack(const IMessageBoxCallback* apCallback, uint32_t aStackId) noexcept
{
    static const auto* table = s_scriptCallbackVtable.GetPtr();
    return apCallback && *reinterpret_cast<void* const*>(apCallback) == table &&
           static_cast<const ScriptMessageBoxCallback*>(apCallback)->stackId == aStackId;
}

bool Queued(const IMessageBoxCallback* apCallback) noexcept
{
    const auto* queue = s_queue.Get();
    if (!queue || !s_queueLock.Get())
        return false;
    const std::lock_guard lock(*s_queueLock.Get());
    for (uint32_t i = 0; i < queue->size; ++i)
        if (queue->pData[i] && queue->pData[i]->pCallback == apCallback)
            return true;
    return false;
}

void Dismiss(const IMessageBoxCallback* apCallback) noexcept
{
    const auto* queue = s_queue.Get();
    if (!queue || !s_queueLock.Get())
        return;
    bool shown = false;
    bool more = false;
    {
        // 52284 takes this recursive lock and destroys the entry even if it no longer finds it.
        const std::lock_guard lock(*s_queueLock.Get());
        for (uint32_t i = 0; i < queue->size; ++i)
        {
            auto* box = queue->pData[i];
            if (box && box->pCallback == apCallback)
            {
                shown = i + 1 == queue->size;
                s_remove(nullptr, box);
                more = queue->size != 0;
                break;
            }
        }
    }
    if (!shown)
        return;
    const BSFixedString name("MessageBoxMenu");
    if (auto* ui = UI::Get())
        if (auto* menu = static_cast<BoxMenu*>(ui->FindMenuByName(name)))
            menu->showing = false; // SelectOption clears this after removing the front entry.
    if (auto* messages = UIMessageQueue::Get())
        messages->AddMessage(name, more ? UIMessage::kShow : UIMessage::kHide, nullptr);
}

bool AnswerStack(uint32_t aStackId, uint8_t aResult) noexcept
{
    bool last = false;
    MessageBoxData* pData = FindForStack(aStackId, last);
    if (!pData)
        return false;
    IMessageBoxCallback* pCallback = pData->pCallback;
    s_remove.Get()(nullptr, pData);
    // No movie closes it: hidden here once nothing else is queued.
    if (last)
        if (auto* pQueue = UIMessageQueue::Get())
            pQueue->AddMessage(BSFixedString("MessageBoxMenu"), UIMessage::kHide, nullptr);
    pCallback->Run(aResult);
    if (_InterlockedDecrement(reinterpret_cast<volatile long*>(&pCallback->refCount)) == 0)
        (*reinterpret_cast<void (***)(IMessageBoxCallback*, uint32_t)>(pCallback))[0](pCallback,
                                                                                      1); // the engine's delete
    return true;
}
} // namespace MessageBoxes

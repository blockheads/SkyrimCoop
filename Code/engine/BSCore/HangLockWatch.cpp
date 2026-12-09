// Hang diagnostics: the loaded actors' reference locks, logged and named by the watchdog and the lock-order checker.
#include <Actor.h>
#include <BSCore/LockOrder.h>
#include <Hooks/Diagnostics.h>
#include <combat/ActorUpkeep.h>
#include <core/World.h>
#include <ports/IActorBridge.h>

#include <atomic>
#include <format>

namespace
{
// Every loaded actor, refreshed by the main thread; the watchdog thread peeks at their locks without taking them.
std::atomic<Actor*> s_lockWatch[128]{};

void LogHeldReferenceLocks()
{
    for (const auto& slot : s_lockWatch)
        if (Actor* pActor = slot.load())
        {
            const BSReadWriteLock& cLock = pActor->extraData.lock;
            if (cLock.m_writerThread || cLock.m_lockCount)
                spdlog::error("HangWatchdog: actor {:X} reference lock held: writer thread {}, lock word {:#x}", pActor->formID,
                              uint32_t(cLock.m_writerThread), uint32_t(cLock.m_lockCount));
        }
    spdlog::error("HangWatchdog: (end of held reference locks)");
    LockOrder::LogHeldLocks();
}

bool DescribeReferenceLock(const void* apLock, char* apBuffer, size_t aSize)
{
    for (const auto& slot : s_lockWatch)
        if (Actor* pActor = slot.load(); pActor && &pActor->extraData.lock == apLock)
        {
            *std::format_to_n(apBuffer, static_cast<ptrdiff_t>(aSize - 1), "actor {:X} reference lock", pActor->formID).out = '\0';
            return true;
        }
    return false;
}
} // namespace

void RefreshHangLockWatch() noexcept
{
    [[maybe_unused]] static const bool s_diagnosticSet = []
    {
        const HookDiagnostics::Services& cDiagnostics = HookDiagnostics::Get();
        if (cDiagnostics.SetHangDiagnostic)
            cDiagnostics.SetHangDiagnostic(&LogHeldReferenceLocks);
        // Mutex::Lock1 (13129), the engine's BSSpinLock wait: the lock stays in rdi while it sleeps.
        POINTER_SKYRIMSE(void, s_spinLockWait, 13129);
        if (cDiagnostics.SetSpinLockWait)
            cDiagnostics.SetSpinLockWait(reinterpret_cast<uint64_t>(s_spinLockWait.Get()), [](const CONTEXT& acFrame) -> uint64_t { return acFrame.Rdi; });
        LockOrder::SetLockDescriber(&DescribeReferenceLock);
        return true;
    }();
    size_t index = 0;
    if (auto* pPlayer = Cast<Actor>(TESForm::GetById(0x14)))
        s_lockWatch[index++] = pPlayer;
    for (const uint32_t cFormId : World::Get().GetActorBridge().GetLoadedActorFormIds())
        if (index < std::size(s_lockWatch))
            if (auto* pActor = Cast<Actor>(TESForm::GetById(cFormId)))
                s_lockWatch[index++] = pActor;
    for (; index < std::size(s_lockWatch); ++index)
        s_lockWatch[index] = nullptr;
}

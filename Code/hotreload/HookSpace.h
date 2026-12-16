#pragma once
#include <windows.h>
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace CoopReload
{
// MinHook 1.3.3 needs a new nearby allocation for each 63 x64 hooks. Keep whole
// allocation granules free of game heaps. These reservations have no committed pages.
// Only the loader's startup and the main thread during a swap access this pool.
class HookSpace
{
  public:
    // Budget six blocks for 336 client hooks and one for the loader. Optional probes can use more.
    static constexpr size_t kBlocksPerSwap = 7;

    [[nodiscard]] size_t Remaining() const noexcept { return m_count; }
    [[nodiscard]] bool EnoughForSwap() const noexcept { return Remaining() >= kBlocksPerSwap; }

    // Return the number of free allocation granules seen before filling the reserve.
    [[nodiscard]] size_t Refill() noexcept
    {
        SYSTEM_INFO system{};
        GetSystemInfo(&system);
        const auto step = static_cast<uintptr_t>(system.dwAllocationGranularity);
        const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        // Stay inside MinHook's ±1 GiB for all targets in the executable, including its far end.
        constexpr uintptr_t reach = 0x38000000;
        const auto end = base + reach;
        uintptr_t cursor = base > reach ? base - reach : step;
        size_t free = 0;
        while (cursor < end)
        {
            MEMORY_BASIC_INFORMATION region{};
            if (!VirtualQuery(reinterpret_cast<void*>(cursor), &region, sizeof(region)))
                break;
            const auto next = (std::min)(end, reinterpret_cast<uintptr_t>(region.BaseAddress) + region.RegionSize);
            if (next <= cursor)
                break;
            if (region.State == MEM_FREE)
            {
                const auto first = (cursor + step - 1) & ~(step - 1);
                if (first < next)
                    free += (next - first) / step;
                for (auto at = first; at + step <= next && m_count < m_slots.size(); at += step)
                    if (void* slot = VirtualAlloc(reinterpret_cast<void*>(at), step, MEM_RESERVE, PAGE_NOACCESS))
                        m_slots[m_count++] = slot;
            }
            cursor = next;
        }
        return free;
    }

    [[nodiscard]] bool ReleaseOne() noexcept
    {
        if (!m_count || !VirtualFree(m_slots[m_count - 1], 0, MEM_RELEASE))
            return false;
        --m_count;
        return true;
    }

  private:
    std::array<void*, 256> m_slots{};
    size_t m_count{};
};
} // namespace CoopReload

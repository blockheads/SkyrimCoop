#pragma once

#include <NoCopyMove.h>

#include <atomic>
#include <cstdint>
#include <thread>

// Hooks that read the World on engine job threads, against the cog swap taking it down (harness/HotReload/PluginUnload): a
// reader admitted before Close keeps the World until it leaves; none is admitted while there is no World.
namespace WorldGate
{
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables): the gate itself, atomics every hook thread shares
inline std::atomic<bool> g_open{false};
inline std::atomic<uint32_t> g_readers{0};
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

struct Reader
{
    Reader() noexcept : m_admitted(g_open.load())
    {
        g_readers.fetch_add(1);
        
        if (!m_admitted)
            g_readers.fetch_sub(1);
    }
    ~Reader()
    {
        if (m_admitted)
            g_readers.fetch_sub(1);
    }
    NO_COPY_MOVE(Reader);
    explicit operator bool() const noexcept { return m_admitted; }

  private:
    bool m_admitted;
};

// World::SetCurrent, with a World.
inline void Open() noexcept
{
    g_open.store(true);
}
// Before the World goes (World::SetCurrent(nullptr), PluginUnload): no new reader, and the ones inside have left.
inline void Close() noexcept
{
    g_open.store(false);
    while (g_readers.load())
        std::this_thread::yield();
}
} // namespace WorldGate

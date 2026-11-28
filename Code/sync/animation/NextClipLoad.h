#pragma once

#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <utility>

// The request that waits for a process's instant-set load under way (set 4). Its callback slot is held by its count
// (39731) and the file job names the callback by pointer only (63998), so a slot replaced while its load is queued frees
// what 63997 calls. One load at a time, as the engine's own (39291); the newest request goes next, one it replaced is
// dropped (its flag set: nothing to wait for).
struct NextClipLoad
{
    using Done = std::shared_ptr<std::atomic<bool>>;

    void Wait(std::string aEvent, Done aDone) noexcept
    {
        if (m_done)
            m_done->store(true, std::memory_order_release);
        m_event = std::move(aEvent);
        m_done = std::move(aDone);
    }

    // At the load's report: the request to make next.
    [[nodiscard]] std::optional<std::pair<std::string, Done>> Take() noexcept
    {
        if (!m_done)
            return std::nullopt;
        return std::pair{std::exchange(m_event, {}), std::exchange(m_done, nullptr)};
    }

private:
    std::string m_event;
    Done m_done;
};

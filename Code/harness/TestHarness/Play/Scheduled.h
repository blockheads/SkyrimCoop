#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>
#include <vector>

namespace TestHarness::Controls
{
// together() submits the first input in each game against that game's steady clock.
class Scheduled
{
    using Json = nlohmann::json;
    struct Entry
    {
        uint64_t id;
        double at;
        bool inWorld;
        std::string command;
        Json request;
        Json reply;
    };
    uint64_t m_frame{}, m_next{};
    std::vector<Entry> m_entries;

  public:
    [[nodiscard]] Json Clock(double aNowMs) const
    {
        return {{"ok", true}, {"now_ms", aNowMs}, {"frame", m_frame}};
    }

    [[nodiscard]] Json Queue(std::string_view aCommand, Json aRequest, bool aInWorld)
    {
        const double at = aRequest.value("at", -1.0);
        if (at < 0 || !std::isfinite(at))
            return {{"ok", false}, {"error", "invalid input time"}};
        // A disconnected caller can abandon its replies. Never evict a pending press or release.
        if (m_entries.size() >= 64)
        {
            const auto done =
                std::ranges::find_if(m_entries, [](const Entry& aEntry) { return !aEntry.reply.is_null(); });
            if (done == m_entries.end())
                return {{"ok", false}, {"error", "input queue full"}};
            m_entries.erase(done);
        }
        aRequest.erase("at");
        m_entries.push_back({++m_next, at, aInWorld, std::string(aCommand), std::move(aRequest), {}});
        return {{"ok", true}, {"queued", m_next}};
    }

    void Poll(double aNowMs, bool aInWorld, const auto& aSend)
    {
        ++m_frame;
        for (auto& entry : m_entries)
        {
            if (!entry.reply.is_null())
                continue;
            const bool changed = entry.inWorld != aInWorld;
            if (!changed && entry.at > aNowMs)
                continue;
            auto result = changed ? Json{{"ok", false}, {"error", "world changed before scheduled input"}}
                                  : aSend(entry.command, entry.request);
            entry.reply = {{"ok", true},
                           {"done", true},
                           {"frame", m_frame},
                           {"ms", aNowMs},
                           {"late_ms", aNowMs - entry.at},
                           {"result", std::move(result)}};
            entry.request.clear();
        }
    }

    [[nodiscard]] Json Take(uint64_t aId)
    {
        const auto it = std::ranges::find(m_entries, aId, &Entry::id);
        if (it == m_entries.end())
            return {{"ok", false}, {"error", "unknown scheduled input"}};
        if (it->reply.is_null())
        {
            const auto waiting =
                std::ranges::count_if(m_entries, [](const Entry& aEntry) { return aEntry.reply.is_null(); });
            return {{"ok", true}, {"done", false}, {"waiting", waiting}};
        }
        // Kept until the queue needs the room: a reply can be lost, so the caller may ask again.
        return it->reply;
    }
};
} // namespace TestHarness::Controls

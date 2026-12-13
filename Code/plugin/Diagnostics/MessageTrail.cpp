#include <Diagnostics/MessageTrail.h>
#include <algorithm>
#include <format>

namespace Diagnostics
{
void MessageTrail::Add(MessageEntry aEntry)
{
    aEntry.Seq = m_next++;
    m_entries.push_back(aEntry);
    while (!m_entries.empty() && (m_entries.size() > m_limit || aEntry.TimeMs - m_entries.front().TimeMs > m_duration))
    {
        if (!m_entries.front().Local)
            m_droppedThrough = m_entries.front().TimeMs;
        m_entries.pop_front();
    }
}

std::vector<MessageEntry> MessageTrail::Since() const
{
    return {m_entries.begin(), m_entries.end()};
}

NetworkSample MessageTrail::NetworkUsage(int64_t aNowMs, int64_t aWindowMs) const noexcept
{
    // Multiple messages can share a millisecond. Exclude the whole tick if any part of it was lost.
    auto after = aNowMs - aWindowMs;
    if (m_droppedThrough)
        after = std::max(after, *m_droppedThrough);
    if (after >= aNowMs)
        return {};
    NetworkSample sample{0, aNowMs - after};
    for (const auto& entry : m_entries)
        if (!entry.Local && entry.TimeMs > after && entry.TimeMs <= aNowMs)
            sample.Bytes += entry.Size;
    return sample;
}

MessageTrail& Messages()
{
    static MessageTrail recent(65536, 300000);
    return recent;
}

std::string FormatMessages(const std::vector<MessageEntry>& aEntries)
{
    std::string lines;
    for (const auto& entry : aEntries)
        std::format_to(std::back_inserter(lines), "{} t={} {} {} peer={:x} {}B {}\n", entry.TimeMs, entry.SessionTick,
                       static_cast<char>(entry.Way), entry.Name, entry.Peer, entry.Size,
                       entry.Local ? "local" : "network");
    return lines;
}
} // namespace Diagnostics

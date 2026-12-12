#include <Diagnostics/MessageTrail.h>
#include <format>

namespace Diagnostics
{
void MessageTrail::Add(MessageEntry aEntry)
{
    aEntry.Seq = m_next++;
    m_entries.push_back(aEntry);
    while (!m_entries.empty() && (m_entries.size() > m_limit || aEntry.TimeMs - m_entries.front().TimeMs > m_duration))
        m_entries.pop_front();
}

std::vector<MessageEntry> MessageTrail::Since() const
{
    return {m_entries.begin(), m_entries.end()};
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

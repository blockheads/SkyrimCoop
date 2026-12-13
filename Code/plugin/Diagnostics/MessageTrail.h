#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <vector>

namespace Diagnostics
{
enum class MessageWay : char
{
    Sent = 'S',
    Received = 'R',
    HostIn = 'I',
    HostOut = 'O'
};

struct MessageEntry
{
    int64_t TimeMs{};
    uint64_t SessionTick{};
    MessageWay Way{MessageWay::Sent};
    const char* Name{}; // An opcode literal, never a packet buffer.
    uint64_t Peer{};
    uint32_t Size{};
    uint64_t Seq{};
    bool Local{};
};

struct NetworkSample
{
    uint64_t Bytes{};
    int64_t Milliseconds{};
};

// A single frame thread observes enet and takes snapshots. Only a snapshot can go to the file writer.
class MessageTrail
{
  public:
    MessageTrail(size_t aLimit, int64_t aDuration) : m_limit(aLimit), m_duration(aDuration)
    {
    }
    void Add(MessageEntry aEntry);
    [[nodiscard]] std::vector<MessageEntry> Since() const;
    [[nodiscard]] NetworkSample NetworkUsage(int64_t aNowMs, int64_t aWindowMs) const noexcept;

  private:
    size_t m_limit;
    int64_t m_duration;
    uint64_t m_next{};
    std::optional<int64_t> m_droppedThrough;
    std::deque<MessageEntry> m_entries;
};

[[nodiscard]] std::string FormatMessages(const std::vector<MessageEntry>& aEntries);
MessageTrail& Messages();
} // namespace Diagnostics

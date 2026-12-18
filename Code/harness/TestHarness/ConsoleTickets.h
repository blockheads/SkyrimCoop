#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace TestHarness
{
// Console lines the harness waits on and what each printed once it ran. Pure: UnitTests.
class ConsoleTickets
{
  public:
    struct Ticket
    {
        uint64_t Id;
        std::string Line;
        uint32_t Target;
        std::vector<std::string> Output;
    };

    static constexpr size_t kKept = 256;

    uint64_t Expect(std::string aLine, uint32_t aTarget)
    {
        m_waiting.push_back({m_next, std::move(aLine), aTarget, {}});
        return m_next++;
    }

    // The first waiting ticket for this text, case ignored as the console reads it.
    std::optional<Ticket> Claim(std::string_view aText)
    {
        const auto cFound =
            std::ranges::find_if(m_waiting, [aText](const Ticket& acTicket) { return Same(acTicket.Line, aText); });
        if (cFound == m_waiting.end())
            return std::nullopt;
        Ticket ticket = std::move(*cFound);
        m_waiting.erase(cFound);
        return ticket;
    }

    void Ran(Ticket aTicket)
    {
        m_ran[aTicket.Id] = std::move(aTicket.Output);
        while (m_ran.size() > kKept)
            m_ran.erase(m_ran.begin());
    }

    // What the ticket's line printed once it ran; none while it waits. Read again on each ask: a reply can be lost.
    [[nodiscard]] std::optional<std::vector<std::string>> Result(uint64_t aId) const
    {
        const auto cRan = m_ran.find(aId);
        if (cRan == m_ran.end())
            return std::nullopt;
        return cRan->second;
    }

  private:
    static bool Same(std::string_view aLeft, std::string_view aRight)
    {
        return std::ranges::equal(
            aLeft, aRight, [](unsigned char aA, unsigned char aB) { return std::tolower(aA) == std::tolower(aB); });
    }

    std::deque<Ticket> m_waiting;
    std::map<uint64_t, std::vector<std::string>> m_ran;
    uint64_t m_next{1};
};
} // namespace TestHarness

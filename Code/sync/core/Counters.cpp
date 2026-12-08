#include <core/Counters.h>

#include <deque>
#include <mutex>

namespace Diagnostics::Counters
{
namespace
{
std::mutex& Lock() noexcept
{
    static std::mutex s_lock;
    return s_lock;
}
std::deque<Counter>& All() noexcept
{
    static std::deque<Counter> s_counters; // a deque: addresses stay put as it grows
    return s_counters;
}
} // namespace

Counter& Get(const char* acpName) noexcept
{
    std::scoped_lock _(Lock());
    for (auto& counter : All())
        if (counter.Name == acpName)
            return counter;
    auto& counter = All().emplace_back();
    counter.Name = acpName;
    return counter;
}

std::vector<Reading> Read() noexcept
{
    std::scoped_lock _(Lock());
    std::vector<Reading> readings;
    for (const auto& cCounter : All())
        readings.push_back({cCounter.Name, cCounter.Count.load(), cCounter.Sum.load(), cCounter.Max.load()});
    return readings;
}

void Reset() noexcept
{
    std::scoped_lock _(Lock());
    for (auto& counter : All())
    {
        counter.Count = 0;
        counter.Sum = 0;
        counter.Max = 0;
    }
}
} // namespace Diagnostics::Counters

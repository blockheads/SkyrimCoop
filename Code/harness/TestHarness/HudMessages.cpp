#include "TestHarness/HudMessages.h"

#include <deque>
#include <mutex>

namespace TestHarness::HudMessages
{
namespace
{
// Scripts show them from the VM's threads.
std::mutex s_lock;
std::deque<std::string> s_recent;
constexpr size_t kKept = 32;
uint64_t s_shown{}; // every line since the game started: a cursor for "shown after"
} // namespace

void Shown(const char* apText)
{
    const std::scoped_lock lock(s_lock);
    s_recent.emplace_back(apText ? apText : "");
    ++s_shown;
    if (s_recent.size() > kKept)
        s_recent.pop_front();
}

std::vector<std::string> Recent(uint64_t& aShown)
{
    const std::scoped_lock lock(s_lock);
    aShown = s_shown;
    return {s_recent.begin(), s_recent.end()};
}
} // namespace TestHarness::HudMessages

#include "TestHarness/HudMessages.h"

#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <VersionDb.h>
#include <deque>
#include <mutex>
#include <Functions/Core.h>

namespace TestHarness::HudMessages
{
namespace
{
// Scripts show them from the VM's threads.
std::mutex s_lock;
std::deque<std::string> s_recent;
constexpr size_t kKept = 32;
uint64_t s_shown{}; // every line since the game started: a cursor for "shown after"


// SendHUDMessage::ShowHUDMessage (52933): the text, a sound, and whether to queue it (Utils::ShowHudMessage).
Hooks::TrampolineOf<52933> RealShowHudMessage;

void HookShowHudMessage(const char* acpText, const char* acpSound, bool aQueue)
{
    {
        std::scoped_lock _{s_lock};
        s_recent.emplace_back(acpText ? acpText : "");
        ++s_shown;
        if (s_recent.size() > kKept)
            s_recent.pop_front();
    }
    RealShowHudMessage(acpText, acpSound, aQueue);
}

Hooks::Initializer s_hudMessageHooks([] { HOOK_ID(52933, RealShowHudMessage, HookShowHudMessage); });
} // namespace

std::vector<std::string> Recent(uint64_t& aShown)
{
    std::scoped_lock _{s_lock};
    aShown = s_shown;
    return {s_recent.begin(), s_recent.end()};
}
} // namespace TestHarness::HudMessages

#include <TestHarness/Play/ScriptFixture.h>
#include <adapters/Scripts/ScriptObserver.h>
#include <algorithm>
#include <array>
#include <mutex>
#include <set>

namespace TestHarness
{
namespace
{
// Diagnostic only. Do not retain VM objects or call Skyrim under this leaf lock.
std::mutex s_namesLock;
std::set<std::string> s_playerCalls;

void RecordCall(BSScript::IFunction& aFunction)
{
    const auto* type = aFunction.GetObjectTypeName().AsAscii();
    const auto* name = aFunction.GetName().AsAscii();
    if (!type || !name)
        return;
    // A repeated polling script should neither allocate nor take the lock on every update.
    struct Last
    {
        const char* type{};
        const char* name{};
    };
    static thread_local std::array<Last, 64> cache;
    auto& last = cache[(reinterpret_cast<uintptr_t>(&aFunction) >> 4) % cache.size()];
    if (last.type == type && last.name == name)
        return;
    last = {type, name};
    const auto label = std::string(type) + "." + name;
    const std::lock_guard guard(s_namesLock);
    if (s_playerCalls.size() < 128)
        s_playerCalls.insert(label);
}

void ObserveCall(const Coop::ScriptView& aView, const Coop::NativePlan& aPlan, const Coop::NativeKind& aKind,
                 uint32_t aSelf, BSScript::IFunction& aFunction)
{
    if (aView.local != aView.host || aPlan.cause.personal || !aSelf || aKind.task != Coop::NativeTask::Other ||
        aKind.award != Coop::Award::None || aKind.relationship || aKind.timer.action != Coop::Registration::None)
        return;
    constexpr uint32_t kPlayer = 0x14;
    if (aSelf == kPlayer || std::ranges::any_of(aView.party, [aSelf](const auto& aPlayer) {
            return aPlayer.copy && aPlayer.copy->form == aSelf;
        }))
        RecordCall(aFunction);
}
} // namespace

std::vector<std::string> UnclassifiedPlayerCalls()
{
    const std::lock_guard guard(s_namesLock);
    return {s_playerCalls.begin(), s_playerCalls.end()};
}
} // namespace TestHarness

namespace Coop::Native
{
std::atomic<ScriptObserver> g_scriptObserver{&TestHarness::ObserveCall};
} // namespace Coop::Native

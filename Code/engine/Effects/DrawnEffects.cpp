#include <Effects/DrawnEffects.h>

#include <mutex>
#include <unordered_map>

namespace
{
// Effects start and stop on actor jobs and the main thread; our update reads on the VM job.
std::mutex s_lock;
std::unordered_map<const void*, uint32_t> s_effects;
} // namespace

namespace DrawnEffects
{
void Record(const void* apController, uint32_t aEffectId) noexcept
{
    const std::scoped_lock cLock(s_lock);
    s_effects[apController] = aEffectId;
}

void Forget(const void* apController) noexcept
{
    const std::scoped_lock cLock(s_lock);
    s_effects.erase(apController);
}

uint32_t Find(const void* apController) noexcept
{
    const std::scoped_lock cLock(s_lock);
    const auto it = s_effects.find(apController);
    return it != s_effects.end() ? it->second : 0;
}
} // namespace DrawnEffects

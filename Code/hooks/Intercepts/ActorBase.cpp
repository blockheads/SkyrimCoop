#include <Forms/TESActorBase.h>
#include <Functions/Forms.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/ActorBase.h>
#include <atomic>

namespace Hooks
{
namespace
{
std::atomic<ActorBaseChange> s_changed;

struct AddBaseChange : Detour<24385>
{
    static constexpr bool kRecorded = false; // Cell loads mark many leveled actor bases.

    static bool Hook(TESActorBase* apBase, uint32_t aFlags)
    {
        const auto id = apBase->formID;
        const bool recorded = Real(apBase, aFlags);
        if (const auto changed = s_changed.load())
            changed(id, aFlags, recorded);
        return recorded;
    }
};

Initializer s_base([] { Install<AddBaseChange>(); });
} // namespace

void SetActorBaseChangeCallback(ActorBaseChange aCallback) noexcept
{
    s_changed = aCallback;
}
} // namespace Hooks

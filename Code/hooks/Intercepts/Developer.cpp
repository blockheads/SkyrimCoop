#include <Functions/Core.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/Developer.h>

namespace Hooks
{
namespace
{
DeveloperCallbacks s_developer{};

// These condition functions return success and write the actual answer to the last argument.
struct ShouldAttackKill : Detour<21744>
{
    static constexpr bool kRecorded = false;
    static bool Hook(void* apSubject, void* apTarget, void* apOther, double* apAnswer)
    {
        const bool ok = Real(apSubject, apTarget, apOther, apAnswer);
        if (ok && apAnswer && s_developer.attack)
            *apAnswer = s_developer.attack(apSubject, apTarget, *apAnswer != 0.0) ? 1.0 : 0.0;
        return ok;
    }
};

struct LastHostile : Detour<21743>
{
    static constexpr bool kRecorded = false;
    static bool Hook(void* apSubject, void* apTarget, void* apOther, double* apAnswer)
    {
        const bool ok = Real(apSubject, apTarget, apOther, apAnswer);
        if (ok && apAnswer && s_developer.lastHostile)
            *apAnswer = s_developer.lastHostile(*apAnswer != 0.0) ? 1.0 : 0.0;
        return ok;
    }
};

Initializer s_hooks([] {
    Install<ShouldAttackKill>();
    Install<LastHostile>();
});
} // namespace

void SetDeveloperCallbacks(DeveloperCallbacks aCallbacks)
{
    s_developer = aCallbacks;
}
} // namespace Hooks

#include <Functions/Core.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/Creation.h>

namespace Hooks
{
namespace
{
OnChangeName s_changed;

struct ChangeName : Detour<52415>
{
    static void Hook(void* apMenu, const char* apName)
    {
        const auto menu = reinterpret_cast<uintptr_t>(apMenu);
        const bool nonempty = apName && *apName;
        Real(apMenu, apName);
        if (s_changed)
            s_changed(menu, nonempty);
    }
};

Initializer s_creation([] { Install<ChangeName>(); });
} // namespace

void SetCreationCallback(OnChangeName aCallback)
{
    s_changed = aCallback;
}
} // namespace Hooks

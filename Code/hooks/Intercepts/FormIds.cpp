#include <Functions/SaveLoad.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/FormIds.h>

namespace Hooks
{
namespace
{
FormIdCallbacks s_callbacks{};

struct WriteId : Detour<36047>
{
    static constexpr bool kRecorded = false;
    static void Hook(BGSSaveFormBuffer* apBuffer, uint64_t aId)
    {
        if (!s_callbacks.write || !s_callbacks.write(apBuffer, aId, nullptr))
            Real(apBuffer, aId);
    }
};

struct WriteForm : Detour<36048>
{
    static constexpr bool kRecorded = false;
    static void Hook(BGSSaveFormBuffer* apBuffer, TESForm* apForm)
    {
        if (!s_callbacks.write || !s_callbacks.write(apBuffer, 0, apForm))
            Real(apBuffer, apForm);
    }
};

struct ReadId : Detour<36000>
{
    static constexpr bool kRecorded = false;
    static bool Hook(BGSLoadFormBuffer* apBuffer, uint32_t& aId)
    {
        if (s_callbacks.read)
            if (const auto missing = s_callbacks.read(apBuffer, aId))
                return *missing;
        return Real(apBuffer, aId);
    }
};

Initializer s_ids([] {
    Install<WriteId>();
    Install<WriteForm>();
    Install<ReadId>();
});
} // namespace

void SetFormIdCallbacks(FormIdCallbacks aCallbacks)
{
    s_callbacks = aCallbacks;
}
} // namespace Hooks

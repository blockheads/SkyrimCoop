#include <Functions/Core.h>
#include <Functions/SaveLoad.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/SaveList.h>

namespace Hooks
{
namespace
{
SaveListCallbacks s_callbacks{};

struct PrepareSaveRows : Hooks::Detour<52893>
{
    static void Hook(UISaveLoadManager* apManager, GFxMovie** apMovie)
    {
        if (!s_callbacks.saves || !s_callbacks.saves(apManager, apMovie))
            Real(apManager, apMovie);
    }
};

struct PushCharacterRows : Hooks::Detour<52917>
{
    static bool Hook(void* apMap, CharacterRows* apRows)
    {
        const bool result = Real(apMap, apRows);
        if (s_callbacks.characters)
            s_callbacks.characters(apRows);
        return result;
    }
};

Initializer s_saveList([] {
    Install<PrepareSaveRows>();
    Install<PushCharacterRows>();
});
} // namespace

void SetSaveListCallbacks(SaveListCallbacks aCallbacks)
{
    s_callbacks = aCallbacks;
}
} // namespace Hooks

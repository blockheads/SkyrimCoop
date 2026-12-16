#include <Functions/Actor.h>
#include <Functions/Difficulty.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/Difficulty.h>
#include <TES.h>
#include <atomic>

namespace Hooks
{
namespace
{
std::atomic<const DifficultyCallbacks*> s_callbacks{};

struct SetPlayerDifficulty : Hooks::Detour<40563>
{
    static void Hook(PlayerCharacter* apPlayer, int32_t aChoice)
    {
        const auto* callbacks = s_callbacks.load();
        if (callbacks && callbacks->before)
            aChoice = callbacks->before(aChoice);
        Real(apPlayer, aChoice);
        if (callbacks && callbacks->after)
            callbacks->after();
    }
};

struct WriteSetting : Hooks::Detour<75940>
{
    static constexpr bool kRecorded = false; // One call per setting in the entire collection.

    static bool Hook(INISettingCollection* apCollection, Setting* apSetting)
    {
        const auto* callbacks = s_callbacks.load();
        Setting copy{};
        if (callbacks && callbacks->forWrite && apSetting && callbacks->forWrite(*apSetting, copy))
            return Real(apCollection, &copy);
        return Real(apCollection, apSetting);
    }
};

Initializer s_difficulty([] {
    Install<SetPlayerDifficulty>();
    Install<WriteSetting>();
});
} // namespace

void SetDifficultyCallbacks(const DifficultyCallbacks* apCallbacks) noexcept
{
    s_callbacks = apCallbacks;
}
} // namespace Hooks

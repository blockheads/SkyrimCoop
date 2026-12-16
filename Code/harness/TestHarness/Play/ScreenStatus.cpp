#include <AI/Movement/PlayerControls.h>
#include <TES.h>
#include <TestHarness/Play/ScreenStatus.h>
#include <TestHarness/Play/ScriptVM.h>
#include <VersionDb.h>
#include <nlohmann/json.hpp>
#include <vector>

namespace TestHarness
{
namespace
{
// TESLoadGameEvent runs before the first co-op frame in the new world. Keep values only.
struct LoadedImage
{
    uint32_t form;
    float strength;
};
std::vector<LoadedImage> s_loaded;
uint64_t s_loads{};
} // namespace

void LoadedScreen()
{
    s_loaded.clear();
    auto* world = TES::Get();
    if (!world)
        return;
    ++s_loads;
    for (auto* instance : world->activeImageSpaceModifiers)
        if (const auto* form = instance ? instance->AsForm() : nullptr; form && form->pImod)
            s_loaded.push_back({form->pImod->formID, form->strength});
}

nlohmann::json ScreenStatus()
{
    POINTER_SKYRIMSE(float, strength, 402622);
    POINTER_SKYRIMSE(float, seconds, 402623);
    POINTER_SKYRIMSE(float, clock, 400912);
    const auto* controls = BSInputEnableManager::Get();
    auto* world = TES::Get();
    if (!controls || !world || !strength.Get() || !seconds.Get() || !clock.Get() || !Scripts::Listen())
        return {{"ok", false}, {"error", "Screen state unavailable"}};

    std::vector<uint32_t> imods;
    auto images = nlohmann::json::array();
    for (auto* instance : world->activeImageSpaceModifiers)
        if (const auto* form = instance ? instance->AsForm() : nullptr; form && form->pImod)
        {
            const auto& image = *form->pImod;
            imods.push_back(image.formID);
            const bool started = form->started > ImageSpaceModifierInstanceForm::kNotStarted;
            images.push_back({{"form", image.formID},
                              {"animated", image.animated},
                              {"strength", form->strength},
                              {"duration", image.duration},
                              {"elapsed", started ? *clock.Get() - form->started : 0.f}});
        }
    auto loaded = nlohmann::json::array();
    for (const auto& image : s_loaded)
        loaded.push_back({{"form", image.form}, {"strength", image.strength}});
    return {{"ok", true},
            {"last_load", {{"number", s_loads}, {"images", std::move(loaded)}}},
            {"controls", controls->enabledControls},
            {"imods", std::move(imods)},
            {"images", std::move(images)},
            {"shake", {{"strength", *strength.Get()}, {"seconds", *seconds.Get()}}}};
}
} // namespace TestHarness

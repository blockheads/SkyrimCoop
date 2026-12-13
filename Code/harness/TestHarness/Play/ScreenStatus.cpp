#include <AI/Movement/PlayerControls.h>
#include <TES.h>
#include <TestHarness/Play/ScreenStatus.h>
#include <VersionDb.h>
#include <nlohmann/json.hpp>

namespace TestHarness
{
nlohmann::json ScreenStatus()
{
    POINTER_SKYRIMSE(float, strength, 402622);
    POINTER_SKYRIMSE(float, seconds, 402623);
    POINTER_SKYRIMSE(float, clock, 400912);
    const auto* controls = BSInputEnableManager::Get();
    auto* world = TES::Get();
    if (!controls || !world || !strength.Get() || !seconds.Get() || !clock.Get())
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
    return {{"ok", true},
            {"controls", controls->enabledControls},
            {"imods", std::move(imods)},
            {"images", std::move(images)},
            {"shake", {{"strength", *strength.Get()}, {"seconds", *seconds.Get()}}}};
}
} // namespace TestHarness

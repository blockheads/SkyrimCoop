#include <AI/Movement/PlayerControls.h>
#include <TES.h>
#include <TestHarness/Play/ScreenStatus.h>
#include <TestHarness/Play/ScriptVM.h>
#include <VersionDb.h>
#include <nlohmann/json.hpp>
#include <vector>

namespace TestHarness
{
nlohmann::json ScreenStatus()
{
    POINTER_SKYRIMSE(float, strength, 402622);
    POINTER_SKYRIMSE(float, seconds, 402623);
    const auto* controls = BSInputEnableManager::Get();
    auto* world = TES::Get();
    if (!controls || !world || !strength.Get() || !seconds.Get() || !Scripts::Listen())
        return {{"ok", false}, {"error", "Screen state unavailable"}};

    std::vector<uint32_t> imods;
    for (auto* instance : world->activeImageSpaceModifiers)
        if (const auto* form = instance ? instance->AsForm() : nullptr; form && form->pImod)
            imods.push_back(form->pImod->formID);
    return {{"ok", true},
            {"controls", controls->enabledControls},
            {"imods", std::move(imods)},
            {"shake", {{"strength", *strength.Get()}, {"seconds", *seconds.Get()}}}};
}
} // namespace TestHarness

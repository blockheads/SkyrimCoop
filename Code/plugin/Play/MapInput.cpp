#include <Forms/TESForm.h>
#include <Intercepts/Maps.h>
#include <Play/Inputs.h>
#include <Primitives.h>
#include <adapters/Maps/Map.h>
#include <game/GameInput.h>

namespace Coop::Runtime
{
namespace
{
Native::Map s_map;
} // namespace

void MapChanged(const TESForm* apForm, uint32_t aFlags)
{
    if (const auto event = Native::Map::Change(apForm, aFlags))
        if (const auto input = ActionInput())
            input->markers.Post(*event);
}

MapPort& Maps()
{
    return s_map;
}

void MapOpening(UI& aUi, IMenu& aMenu)
{
    s_map.Opening(aUi, aMenu);
}

void AttachMap(bool aAttached)
{
    if (aAttached)
        s_map.Attach();
    else
        s_map.Clear();
}

void ConnectMaps(std::shared_ptr<GameInput> (*apInput)())
{
    // Solo has no inbox. A bound but inactive world must leave its native marker alone.
    static const auto pick = [apInput](std::optional<MapPoint> aPin) {
        const auto input = apInput();
        return !input || input->PickPin(aPin);
    };
    Hooks::SetMapCallbacks({
        .pick = [](const NiPoint3& aPoint, const TESForm& aWorld) {
            return pick(MapPoint{aWorld.formID, aPoint.x, aPoint.y, aPoint.z});
        },
        .remove = [] { return pick({}); },
        .draw = [](MapMenu& aMenu) { s_map.Draw(aMenu); },
        .beforeCompass = [] { s_map.BeforeCompass(); },
        .afterCompass = [](bool aDrew) { s_map.AfterCompass(aDrew); },
    });
}
} // namespace Coop::Runtime

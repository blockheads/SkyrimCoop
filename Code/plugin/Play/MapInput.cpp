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

void Pick(const NiPoint3& aPoint, const TESForm& aWorld)
{
    if (const auto input = ActionInput(); input && input->CanControl())
        input->pins.Post(MapPoint{aWorld.formID, aPoint.x, aPoint.y, aPoint.z});
}

void Remove()
{
    if (const auto input = ActionInput(); input && input->CanControl())
        input->pins.Post({});
}
} // namespace

void MapChanged(const TESForm* apForm, uint32_t aFlags, const void* apCaller)
{
    if (const auto event = Native::Map::Change(apForm, aFlags, apCaller))
        if (const auto input = ActionInput())
            input->markers.Post(*event);
}

MapPort& Maps()
{
    return s_map;
}

void AttachMap(bool aAttached)
{
    if (aAttached)
        s_map.Attach();
    else
        s_map.Clear();
}

void ConnectMaps()
{
    Hooks::SetMapCallbacks({
        .pick = &Pick,
        .remove = &Remove,
        .draw = [](MapMenu& aMenu) { s_map.Draw(aMenu); },
        .beforeCompass = [] { s_map.BeforeCompass(); },
        .afterCompass = [](bool aDrew) { s_map.AfterCompass(aDrew); },
    });
}
} // namespace Coop::Runtime

#include <Actor.h>
#include <Functions/Actor.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/Drops.h>

namespace Hooks
{
namespace
{
Dropping s_dropping;

struct PlayerDrop : Detour<40454>
{
    static uint32_t* Hook(Actor* apActor, uint32_t* apHandle, TESBoundObject* apObject, ExtraDataList* apList,
                          int32_t aCount, const NiPoint3* apPosition, const NiPoint3* apRotation)
    {
        const auto report = BeginDrop(apActor);
        auto* result = Real(apActor, apHandle, apObject, apList, aCount, apPosition, apRotation);
        if (report && result)
            report(*result);
        return result;
    }
};

Initializer s_drop([] { Install<PlayerDrop>(); });
} // namespace

void SetDropCallback(Dropping aCallback)
{
    s_dropping = aCallback;
}

Dropped BeginDrop(const TESObjectREFR* apFrom)
{
    return s_dropping ? s_dropping(apFrom) : Dropped{};
}
} // namespace Hooks

#include <BSInput/ActivateHandler.h>
#include <Functions/Actor.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/Pickup.h>

namespace Hooks
{
namespace
{
OnPickup s_intercept;
AfterActivate s_afterActivate;

struct Activate : Detour<42420>
{
    static void Hook(ActivateHandler* apHandler, ButtonEvent* apButton, PlayerControlsData* apData)
    {
        const bool attempted = apHandler->attempted;
        Real(apHandler, apButton, apData);
        if (s_afterActivate && s_afterActivate(attempted, apHandler->attempted, apHandler->pending))
            apHandler->pending = false;
    }
};

struct Pickup : Detour<40533>
{
    static char Hook(PlayerCharacter* apPlayer, TESObjectREFR* apObject, int32_t aCount, bool aFirst, bool aSecond)
    {
        if (s_intercept && s_intercept(apObject, aCount))
            return false;
        return Real(apPlayer, apObject, aCount, aFirst, aSecond);
    }

    static void Granted(PlayerCharacter& aPlayer, TESObjectREFR& aObject, int32_t aCount)
    {
        Real(&aPlayer, &aObject, aCount, false, true);
    }
};

Initializer s_pickup([] {
    Install<Activate>();
    Install<Pickup>();
});
} // namespace

void SetPickupCallbacks(OnPickup aCallback, AfterActivate aAfter)
{
    s_afterActivate = aAfter;
    s_intercept = aCallback;
}

void GrantedPickup(PlayerCharacter& aPlayer, TESObjectREFR& aObject, int32_t aCount)
{
    Pickup::Granted(aPlayer, aObject, aCount);
}
} // namespace Hooks

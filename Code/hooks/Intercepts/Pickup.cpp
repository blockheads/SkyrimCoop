#include <BSInput/ActivateHandler.h>
#include <Events.h>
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
OnGrabbed s_grabbed;
bool s_watching{};

// CreateMouseSprings (40555) sends this before it tests the body, then lets go of a keyframed one in the same call.
struct Grabs final : BSTEventSink<TESGrabReleaseEvent>
{
    BSTEventResult OnEvent(const TESGrabReleaseEvent* apEvent, const EventDispatcher<TESGrabReleaseEvent>*) override
    {
        if (apEvent && apEvent->ref && apEvent->grabbed && s_grabbed)
            s_grabbed(apEvent->ref);
        return BSTEventResult::kOk;
    }
} s_grabs;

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

void WatchGrabs(bool aOn)
{
    auto* events = EventDispatcherManager::Get();
    if (s_watching == aOn || !events)
        return;
    if (aOn)
        events->grabReleaseEvent.RegisterSink(&s_grabs);
    else
        events->grabReleaseEvent.UnRegisterSink(&s_grabs);
    s_watching = aOn;
}

void SetPickupCallbacks(OnPickup aCallback, AfterActivate aAfter, OnGrabbed aGrabbed)
{
    s_grabbed = aGrabbed;
    s_afterActivate = aAfter;
    s_intercept = aCallback;
}

void GrantedPickup(PlayerCharacter& aPlayer, TESObjectREFR& aObject, int32_t aCount)
{
    Pickup::Granted(aPlayer, aObject, aCount);
}
} // namespace Hooks

#include <Functions/Forms.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/Death.h>
#include <Intercepts/Mounts.h>
#include <atomic>

namespace Hooks
{
namespace
{
std::atomic<const MountCallbacks*> s_callbacks;

struct Initiate : Hooks::Detour<37905>
{
    static bool Hook(Actor* apRider, Actor* apHorse)
    {
        if (const auto* calls = s_callbacks.load())
            return calls->start(apRider, apHorse, &Real);
        return Real(apRider, apHorse);
    }
};

struct Prompt : Hooks::Detour<24716>
{
    static bool Hook(TESNPC* apNpc, TESObjectREFR* apTarget, BSString* apText)
    {
        if (const auto result = PlayerPrompt(apTarget, apText))
            return *result;
        if (Real(apNpc, apTarget, apText))
            return true;
        const auto* calls = s_callbacks.load();
        return calls && calls->offer(apTarget, apText);
    }
};

struct ActivateMount : Hooks::Detour<37864>
{
    static void Hook(Actor* apRider, TESObjectREFR* apTarget, int32_t aFirst, int32_t aSecond, uint8_t aThird)
    {
        if (const auto* calls = s_callbacks.load())
            calls->activate(apRider, apTarget);
        Real(apRider, apTarget, aFirst, aSecond, aThird);
    }
};

struct Attach : Hooks::Detour<41540>
{
    static uint64_t Hook(RefrInteraction* apLink, bool aFlag)
    {
        const auto result = Real(apLink, aFlag);
        if (const auto* calls = s_callbacks.load())
            calls->attached(apLink);
        return result;
    }
};

struct Detach : Hooks::Detour<41539>
{
    static uint64_t Hook(RefrInteraction* apLink, bool aFlag)
    {
        if (const auto* calls = s_callbacks.load())
            return calls->detach(apLink, aFlag, &Real);
        return Real(apLink, aFlag);
    }
};

struct SeatRider : Hooks::Detour<40358>
{
    static uint32_t Hook(RefrInteraction* apLink, Actor** apRider, Actor** apHorse)
    {
        if (const auto* calls = s_callbacks.load())
            return calls->seat(apLink, apRider, apHorse, &Real);
        return Real(apLink, apRider, apHorse);
    }
};

struct OnSeated : Hooks::Detour<40353>
{
    static uint32_t Hook(RefrInteraction* apLink)
    {
        if (const auto* calls = s_callbacks.load())
            return calls->result(apLink, false, &Real);
        return Real(apLink);
    }
};

struct UpdateInteraction : Hooks::Detour<40356>
{
    static uint32_t Hook(RefrInteraction* apLink)
    {
        if (const auto* calls = s_callbacks.load())
            return calls->result(apLink, true, &Real);
        return Real(apLink);
    }
};

struct AttachController : Hooks::Detour<20319>
{
    static NiTimeController* Hook(uint32_t* apRider, NiAVObject* apRoot, uint32_t* apHorse, NiAVObject* apNode,
                                  const NiTransform* apOffset, bool aPhysics)
    {
        auto* result = Real(apRider, apRoot, apHorse, apNode, apOffset, aPhysics);
        if (const auto* calls = s_callbacks.load(); calls && result)
            calls->controller(apRider, apHorse, apRoot, result);
        return result;
    }
};

struct AttachManager : Hooks::Detour<63365>
{
    static bool Hook(BSAnimationGraphManager* apHorse, BSAnimationGraphManager** apRider,
                     GameArray<BSAnimationGraphChannel*>* apChannels)
    {
        const bool result = Real(apHorse, apRider, apChannels);
        if (const auto* calls = s_callbacks.load(); calls && result)
            calls->graphs(apHorse, apRider, apChannels, true);
        return result;
    }
};

struct DetachManager : Hooks::Detour<63367>
{
    static bool Hook(BSAnimationGraphManager* apHorse, BSAnimationGraphManager** apRider,
                     GameArray<BSAnimationGraphChannel*>* apChannels)
    {
        const bool result = Real(apHorse, apRider, apChannels);
        if (const auto* calls = s_callbacks.load(); calls && result)
            calls->graphs(apHorse, apRider, apChannels, false);
        return result;
    }
};

struct ManagerUpdate : Hooks::Detour<63358>
{
    static constexpr bool kRecorded = false;
    static void Hook(BSAnimationGraphManager* apManager, BSAnimationUpdateData* apData)
    {
        const auto* calls = s_callbacks.load();
        const bool reading = calls && calls->read();
        Real(apManager, apData);
        if (reading)
            calls->done();
    }
};

struct ControllerUpdate : Hooks::Detour<20318>
{
    static constexpr bool kRecorded = false;
    static void Hook(NiTimeController* apController, float aTime)
    {
        const auto* calls = s_callbacks.load();
        const bool reading = calls && calls->read();
        Real(apController, aTime);
        if (reading)
            calls->done();
    }
};

Initializer s_mounts([] {
    Install<Initiate>();
    Install<Prompt>();
    Install<ActivateMount>();
    Install<Attach>();
    Install<Detach>();
    Install<SeatRider>();
    Install<OnSeated>();
    Install<UpdateInteraction>();
    Install<AttachController>();
    Install<AttachManager>();
    Install<DetachManager>();
    Install<ManagerUpdate>();
    Install<ControllerUpdate>();
});
} // namespace

void SetMountCallbacks(const MountCallbacks* apCallbacks)
{
    s_callbacks.store(apCallbacks);
}
} // namespace Hooks

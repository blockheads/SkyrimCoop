#include <Functions/Forms.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <Intercepts/Mounts.h>
#include <atomic>

namespace Hooks
{
namespace
{
std::atomic<const MountCallbacks*> s_callbacks;

struct Initiate : Detour<37905>
{
    static bool Hook(Actor* apRider, Actor* apHorse)
    {
        if (const auto* calls = s_callbacks.load())
            return calls->start(apRider, apHorse, &Real);
        return Real(apRider, apHorse);
    }
};

struct Prompt : Detour<24716>
{
    static bool Hook(TESNPC* apNpc, TESObjectREFR* apTarget, BSString* apText)
    {
        if (Real(apNpc, apTarget, apText))
            return true;
        const auto* calls = s_callbacks.load();
        return calls && calls->offer(apTarget, apText);
    }
};

struct Activate : Detour<37864>
{
    static void Hook(Actor* apRider, TESObjectREFR* apTarget, int32_t aFirst, int32_t aSecond, uint8_t aThird)
    {
        Real(apRider, apTarget, aFirst, aSecond, aThird);
        if (const auto* calls = s_callbacks.load())
            calls->activate(apRider, apTarget);
    }
};

struct Attach : Detour<41540>
{
    static uint64_t Hook(RefrInteraction* apLink, bool aFlag)
    {
        const auto result = Real(apLink, aFlag);
        if (const auto* calls = s_callbacks.load())
            calls->attached(apLink);
        return result;
    }
};

struct Detach : Detour<41539>
{
    static uint64_t Hook(RefrInteraction* apLink, bool aFlag)
    {
        if (const auto* calls = s_callbacks.load())
            return calls->detach(apLink, aFlag, &Real);
        return Real(apLink, aFlag);
    }
};

struct SeatRider : Detour<40358>
{
    static uint32_t Hook(RefrInteraction* apLink, Actor** apRider, Actor** apHorse)
    {
        if (const auto* calls = s_callbacks.load())
            return calls->seat(apLink, apRider, apHorse, &Real);
        return Real(apLink, apRider, apHorse);
    }
};

struct OnSeated : Detour<40353>
{
    static uint32_t Hook(RefrInteraction* apLink)
    {
        const auto result = Real(apLink);
        if (const auto* calls = s_callbacks.load())
            calls->result(apLink, result);
        return result;
    }
};

struct UpdateInteraction : Detour<40356>
{
    static uint32_t Hook(RefrInteraction* apLink)
    {
        const auto result = Real(apLink);
        if (const auto* calls = s_callbacks.load())
            calls->result(apLink, result);
        return result;
    }
};

struct AttachController : Detour<20319>
{
    static NiTimeController* Hook(uint32_t* apRider, NiAVObject* apRoot, uint32_t* apHorse, NiAVObject* apNode,
                          const NiTransform* apOffset, bool aPhysics)
    {
        auto* result = Real(apRider, apRoot, apHorse, apNode, apOffset, aPhysics);
        if (const auto* calls = s_callbacks.load(); calls && result)
            calls->controller(apRoot, result);
        return result;
    }
};

struct AttachManager : Detour<63365>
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

struct DetachManager : Detour<63367>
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

struct ManagerUpdate : Detour<63358>
{
    static constexpr bool kRecorded = false;
    static void Hook(BSAnimationGraphManager* apManager, BSAnimationUpdateData* apData)
    {
        const auto* calls = s_callbacks.load();
        if (calls)
            calls->read();
        Real(apManager, apData);
        if (calls)
            calls->done();
    }
};

struct ControllerUpdate : Detour<20318>
{
    static constexpr bool kRecorded = false;
    static void Hook(NiTimeController* apController, float aTime)
    {
        const auto* calls = s_callbacks.load();
        if (calls)
            calls->read();
        Real(apController, aTime);
        if (calls)
            calls->done();
    }
};

Initializer s_mounts([] {
    Install<Initiate>();
    Install<Prompt>();
    Install<Activate>();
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

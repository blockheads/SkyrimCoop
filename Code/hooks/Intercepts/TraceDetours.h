#pragma once
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/Havok.h>
#include <Functions/Interface.h>
#include <Functions/Misc.h>
#include <Hooks/Detour.h>
#include <Intercepts/Observers.h>

// Only the harness compiles and installs these. No production hook shares their addresses.
namespace Hooks::Trace
{
void Story(int32_t aCode, const uint32_t* apEvent, const TESForm* apForm);
void Activate(void* apEntity, Engine::SignatureOf<60849>* apReal);
void Island(const void* apIsland);
uint64_t Update(AnimationFileManager* apManager, Engine::SignatureOf<63980>* apReal);
void LetGo(const PlayerCharacter* apPlayer, const void* apCaller);

struct StoryLog : Detour<32374>
{
    static void Hook(void* apManager, int32_t aCode, const uint32_t* apEvent, TESForm* apForm, TESForm* apNode,
                     bool aConsumed, float aFirst, float aSecond)
    {
        Story(aCode, apEvent, apForm);
        Real(apManager, aCode, apEvent, apForm, apNode, aConsumed, aFirst, aSecond);
    }
};

struct ActivateBody : Detour<60849>
{
    static void Hook(void* apEntity)
    {
        Activate(apEntity, &Real);
    }
};

// Every let-go of the Activate grab, with UpdateGrab 40556's first let-go conditions as they stand (physics.md).
struct DestroySprings : Detour<40557>
{
    static void Hook(PlayerCharacter* apPlayer)
    {
        LetGo(apPlayer, _ReturnAddress());
        Real(apPlayer);
    }
};

struct ActivateIsland : Detour<61525>
{
    static void Hook(void* apWorld, void* apIsland)
    {
        Island(apIsland);
        Real(apWorld, apIsland);
    }
};

struct ClipJob : Detour<63980>
{
    static uint64_t Hook(AnimationFileManager* apManager)
    {
        return Update(apManager, &Real);
    }
};

struct FindFragment : Detour<53429>
{
    static bool Hook(void* apMap, uint32_t aQuest, uint32_t aStage, uint32_t aItem, void* apScript, void* apFunction)
    {
        const bool found = Real(apMap, aQuest, aStage, aItem, apScript, apFunction);
        if (const auto* observe = g_questObserver.load(); observe && found)
            observe->fragment(aQuest);
        return found;
    }
};

struct Print : Detour<51110>
{
    static void Hook(ConsoleLog* apLog, const char* apFormat, va_list aArguments)
    {
        Real(apLog, apFormat, aArguments);
        if (const auto* observe = g_consoleObserver.load())
            observe->printed(apLog);
    }
};

struct RunQueued : Detour<442673>
{
    static void Hook()
    {
        const auto* observe = g_consoleObserver.load();
        if (observe)
            observe->queue(true);
        Real();
        if (observe)
            observe->queue(false);
    }
};
} // namespace Hooks::Trace

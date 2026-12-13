#pragma once

#include <atomic>
#include <cstdint>

struct BGSStoryEvent;
struct BShkbAnimationGraph;
struct BSFixedString;
struct ConsoleLog;
struct InputEvent;
struct TESForm;

namespace Hooks
{
// The harness owns the slots and publishes only callbacks with module lifetime.
using ChangeObserver = void (*)(const TESForm*, uint32_t, bool, bool);
using SwingObserver = void (*)(const void*, const float*, const float*, float, bool);
using GraphObserver = void (*)(const BShkbAnimationGraph*, const BSFixedString*, bool);
using HudObserver = void (*)(const char*);
enum class InputRoute : uint8_t;
using InputObserver = void (*)(const InputEvent*, InputRoute);

struct QuestTrace
{
    void (*target)(uint32_t, uint32_t, uint32_t);
    void (*fragment)(uint32_t);
    void (*stage)(uint32_t, bool);
    void (*visit)(const BGSStoryEvent&, bool);
};

struct ConsoleTrace
{
    void (*printed)(ConsoleLog*);
    void (*queue)(bool);
};

extern std::atomic<ChangeObserver> g_changeObserver;
extern std::atomic<SwingObserver> g_swingObserver;
extern std::atomic<GraphObserver> g_eventObserver;
extern std::atomic<HudObserver> g_hudObserver;
extern std::atomic<InputObserver> g_inputObserver;
extern std::atomic<const QuestTrace*> g_questObserver;
extern std::atomic<const ConsoleTrace*> g_consoleObserver;
} // namespace Hooks

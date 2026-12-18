#pragma once
#include <Functions/Core.h>
#include <Functions/Forms.h>
#include <Functions/Misc.h>
#include <Functions/Papyrus.h>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace Hooks
{
enum class EventStep : uint8_t
{
    Skip,
    Run,
    Scoped,
};

struct EventScope
{
    alignas(void*) std::byte bytes[192]{};
};

struct ScriptCalls
{
    EventStep (*beforeEvent)(uint64_t, const BSFixedString&, const void*, EventScope&);
    void (*afterEvent)(EventScope&);
    void (*query)(void*, const BSScript::Variable*, const BSScript::Arguments*, const BSFixedString*);
    void (*discard)(const void*);
    void (*start)(const void*, BSScript::Stack*);
    void (*end)(BSScript::Stack*);
    BSScript::CallResult (*native)(BSScript::IFunction*, BSScript::Stack**, void*, BSScript::IVirtualMachine*, bool,
                                   Engine::SignatureOf<104651>*);
    BSScript::CallResult (*method)(BSScript::IFunction*, BSScript::Stack**, void*, BSScript::IVirtualMachine*, bool,
                                   Engine::SignatureOf<105466>*);
    bool (*equal)(BSScript::CodeTasklet*, BSScript::Variable*, BSScript::Variable*);
    bool (*queue)(void*, GuestScripts::DelayFunctor**, Engine::SignatureOf<53954>*);
    std::optional<BSScript::Variable*> (*move)(GuestScripts::DelayFunctor*, BSScript::Variable*, Engine::SignatureOf<56101>*);
    BSScript::Variable* (*cast)(GuestScripts::DelayFunctor*, BSScript::Variable*, Engine::SignatureOf<55744>*);
    BSScript::Variable* (*add)(AddItemFunctor*, BSScript::Variable*, Engine::SignatureOf<56095>*);
    BSScript::Variable* (*remove)(RemoveItemFunctor*, BSScript::Variable*, Engine::SignatureOf<56098>*);
    std::optional<bool> (*condition)(const TESConditionItem*, ConditionCheckParams&, Engine::SignatureOf<29924>*);
};

void SetScriptCalls(const ScriptCalls* apCalls);
// 53955 already has a detour for DeleteFunctor.
bool PostScriptJob(void* apVm, GuestScripts::DelayFunctor** appJob, Engine::SignatureOf<53955>* apReal);
} // namespace Hooks

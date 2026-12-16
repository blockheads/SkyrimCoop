#pragma once
#include <Misc/BSScript.h>
#include <scripts/ScriptCallbacks.h>

namespace Coop::Native
{
struct ScreenCapture;

namespace Papyrus
{
constexpr uint32_t kPlayer = 0x14;

// The engine can enqueue a delayed job inside the native. Only the synchronous call borrows the plan.
struct Invocation
{
    const ScriptCallbacks* calls{};
    ScriptCause cause;
    uint32_t stack{};
    const NativePlan* plan{};
    WatchedItem watch;
    ScreenCapture* message{};
    bool playerMove{};
};
extern thread_local const Invocation* s_active;
extern thread_local const BSScript::StackFrame* s_soloCaller;

struct Classification
{
    NativeKind kind;
    uint32_t callback{};
};
[[nodiscard]] std::optional<Classification> Classify(BSScript::IFunction& aFunction, uintptr_t aImage, uintptr_t aEnd);

[[nodiscard]] inline uintptr_t Key(const void* apAddress)
{
    return reinterpret_cast<uintptr_t>(apAddress);
}

[[nodiscard]] inline WaitingStack IdentifyStack(BSScript::Stack& aStack, BSScript::IVirtualMachine* apVm)
{
    return {aStack.stackId, Key(&aStack), Key(apVm)};
}
[[nodiscard]] BSScript::IVirtualMachine* WaitingVm(WaitingStack aStack);
[[nodiscard]] bool BeginWait(WaitingStack aStack);

[[nodiscard]] inline uint64_t HandleOf(const BSScript::Variable* apValue)
{
    auto* object = apValue ? apValue->GetObject() : nullptr;
    return object ? object->GetHandle() : 0;
}

[[nodiscard]] inline uint32_t Form(const BSScript::Variable* apValue)
{
    const auto handle = HandleOf(apValue);
    return BSScript::IsFormHandle(handle) ? BSScript::FormIdOfHandle(handle) : 0;
}

[[nodiscard]] inline std::string_view Text(const BSFixedString& aName)
{
    return aName.AsAscii() ? aName.AsAscii() : "";
}

[[nodiscard]] inline BSScript::CallResult Empty(BSScript::Stack& aStack)
{
    aStack.returnValue.Clear();
    return BSScript::CallResult::kCompleted;
}
} // namespace Papyrus
} // namespace Coop::Native

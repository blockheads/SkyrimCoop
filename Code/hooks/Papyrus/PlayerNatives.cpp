#include <Papyrus/PlayerNativeCalls.h>
#include <Papyrus/GlobalCall.h>
#include <Papyrus/NativeReach.h>
#include <Papyrus/GuestSight.h>

#include <scripts/RoutedCallEvent.h>
#include <Forms/TESQuest.h>
#include <Papyrus/GuestScripts.h>
#include <scripts/OwnEvents.h>
#include <scripts/PartyNatives.h>
#include <Papyrus/BodyScripts.h>
#include <Misc/GameVM.h>
#include <core/World.h>

#include <atomic>
#include <HookSwitch.h>
#include <Hooks/Sides.h>
#include <Functions/Forms.h>

namespace PlayerNatives
{
namespace
{
// The stacks waiting on another game (stack id -> what the native returns). Its lock is a leaf.
std::mutex s_waitingLock;
std::map<uint32_t, BSScript::Variable::Type> s_waiting;
std::atomic<bool> s_anyWaited{false}; // until then a stack ending skips the lock
std::atomic<bool> s_isGuest{false};

// The quests this guest's own scripts started.
OwnEvents::OwnQuests s_ownQuests;

// TESQuest::EnsureQuestStarted (25003, CommonLibSSE-NG `EnsureQuestStarted(bool& a_result, bool a_startNow)`): every
// start, Quest.Start's and the engine's.
struct QuestStarted : Hooks::Detour<25003>
{
    static bool Hook(TESQuest* apThis, bool* apResult, bool aNow)
    {
        const bool cWasRunning = apThis && (apThis->flags & TESQuest::Flags::Enabled);
        const bool cOk = Real(apThis, apResult, aNow);
        if (apThis && s_ownQuests.Started(apThis->formID, cWasRunning, cOk, s_isGuest.load(std::memory_order_relaxed), GuestScripts::NativeGuest()))
            spdlog::info("PlayerNatives: quest {:X} started by this guest's own script: its own", apThis->formID);
        if (apThis && cOk && !cWasRunning)
            BodyScripts::QuestStarted(apThis->formID, GuestScripts::NativeScript());
        return cOk;
    }
};

Hooks::Initializer s_hooks([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<QuestStarted>();
});

// The call goes out with the stack waiting, as on a latent native (NativeFunctionBase::Call 104651: 104851, then
// kInProgress), until Answer.
BSScript::CallResult Wait(BSScript::IFunction* apFunction, const BSScript::Stack& aStack, BSScript::IVirtualMachine* apVm, RoutedCallEvent aEvent) noexcept
{
    {
        std::scoped_lock _{s_waitingLock};
        s_waiting[aStack.stackId] = apFunction->GetReturnType().type;
        s_anyWaited = true;
    }
    reinterpret_cast<BSScript::VirtualMachine*>(apVm)->WaitOnLatent(aStack.stackId);
    aEvent.ReplyId = aStack.stackId;
    World::Post(std::move(aEvent));
    return BSScript::CallResult::kInProgress;
}

} // namespace

void SetGuest(bool aIsGuest) noexcept
{
    s_isGuest = aIsGuest;
    s_ownQuests.Clear();
}

bool IsGuest() noexcept
{
    return s_isGuest.load(std::memory_order_relaxed);
}

bool IsOwnQuest(uint32_t aFormId) noexcept
{
    return s_ownQuests.Contains(aFormId);
}

BSScript::CallResult SendToHost(BSScript::IFunction* apFunction, BSScript::Stack& aStack, BSScript::IVirtualMachine* apVm,
                                LocalCall aCall, bool aReply) noexcept
{
    if (aReply)
    {
        spdlog::info("PlayerNatives: {}.{} from this guest's script goes to the host, the script waits for its answer", aCall.Class, aCall.Function);
        return Wait(apFunction, aStack, apVm, RoutedCallEvent{.To = CallTo::kHost, .Call = std::move(aCall)});
    }
    aStack.returnValue.Clear();
    if (apFunction->GetReturnType().type == BSScript::Variable::kBoolean)
        aStack.returnValue.Set(true);
    spdlog::info("PlayerNatives: {}.{} from this guest's script goes to the host", aCall.Class, aCall.Function);
    World::Post(RoutedCallEvent{.To = CallTo::kHost, .Call = std::move(aCall)});
    return BSScript::CallResult::kCompleted;
}

BSScript::CallResult SendToGuest(BSScript::IFunction* apFunction, BSScript::Stack& aStack, BSScript::IVirtualMachine* apVm, uint32_t aGuest,
                                 LocalCall aCall) noexcept
{
    RoutedCallEvent event{.To = CallTo::kOwner, .GuestFormId = aGuest, .Call = std::move(aCall)};
    if (apFunction->GetReturnType().type == BSScript::Variable::kEmpty)
    {
        aStack.returnValue.Clear();
        World::Post(std::move(event));
        return BSScript::CallResult::kCompleted;
    }
    return Wait(apFunction, aStack, apVm, std::move(event));
}

BSScript::CallResult SendToPicker(BSScript::Stack& aStack, uint32_t aPicker, LocalCall aCall) noexcept
{
    aStack.returnValue.Clear();
    World::Post(RoutedCallEvent{.To = CallTo::kPicker, .GuestFormId = aPicker, .Call = std::move(aCall)});
    return BSScript::CallResult::kCompleted;
}

void Answer(uint32_t aReplyId, const LocalValue& acResult) noexcept
{
    if (GuestSight::Answer(aReplyId, acResult))
        return;
    BSScript::Variable::Type returnType{};
    {
        std::scoped_lock _{s_waitingLock};
        const auto waiting = s_waiting.extract(aReplyId);
        if (!waiting)
            return; // the stack ended meanwhile
        returnType = waiting.mapped();
    }
    auto* pVm = GameVM::Get() ? GameVM::Get()->virtualMachine : nullptr;
    if (!pVm)
        return;
    BSScript::Variable result;
    GlobalCall::Write(result, acResult);
    // None for a number, a bool or a string: it did not run there.
    switch (result.type == BSScript::Variable::kEmpty ? returnType : BSScript::Variable::kEmpty)
    {
    case BSScript::Variable::kInteger: result.Set(0); break;
    case BSScript::Variable::kFloat: result.Set(0.f); break;
    case BSScript::Variable::kBoolean: result.Set(false); break;
    case BSScript::Variable::kString: result.Set(""); break;
    default: break;
    }
    pVm->ReturnFromLatent(aReplyId, result);
}

void AnswerAll() noexcept
{
    std::vector<uint32_t> waiting;
    {
        std::scoped_lock _{s_waitingLock};
        for (const auto& [cStack, cType] : s_waiting)
            waiting.push_back(cStack);
    }
    for (const uint32_t cStack : waiting)
        Answer(cStack, std::monostate{});
}

void StackEnded(uint32_t aStackId) noexcept
{
    if (!s_anyWaited.load(std::memory_order_relaxed))
        return;
    std::scoped_lock _{s_waitingLock};
    s_waiting.erase(aStackId);
}
} // namespace PlayerNatives

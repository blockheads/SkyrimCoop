#include <Forms/TESFaction.h>
#include <Functions/Actor.h>
#include <Functions/Interface.h>
#include <Functions/References.h>
#include <Misc/ScriptJobs.h>
#include <RTTI.h>
#include <RuntimeVersion.h>
#include <ScopedSet.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Dialogue/Conversations.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Scripts/Dispatch.h>
#include <adapters/Scripts/Filters.h>
#include <algorithm>
#include <array>
#include <format>
#include <new>
#include <scripts/DirectTypes.h>

namespace Coop::Native
{
namespace
{
struct Invocation
{
    const ScriptCallbacks* calls;
    ScriptCause cause;
    uint32_t stack{};
    NativeTask task{};
    bool debit{};
    WatchedItem watch;
};
thread_local const Invocation* s_active;

uintptr_t Key(const void* apAddress)
{
    return reinterpret_cast<uintptr_t>(apAddress);
}

uint64_t HandleOf(const BSScript::Variable* apValue)
{
    auto* object = apValue ? apValue->GetObject() : nullptr;
    return object ? object->GetHandle() : 0;
}

uint32_t Form(const BSScript::Variable* apValue)
{
    const auto handle = HandleOf(apValue);
    return BSScript::IsFormHandle(handle) ? BSScript::FormIdOfHandle(handle) : 0;
}

std::string_view Text(const BSFixedString& aName)
{
    return aName.AsAscii() ? aName.AsAscii() : "";
}

constexpr uint32_t kArguments = 16;
constexpr uint32_t kPlayer = 0x14;

// Own the displaced script values until the native has copied them. No process-wide player switch.
class Frame
{
  public:
    Frame(BSScript::StackFrame& aFrame, uint32_t aCount)
        : m_frame(aFrame), m_count(aCount), m_page(aCount ? aFrame.GetPageForFrame() : 0)
    {
    }
    NO_COPY_MOVE(Frame);
    ~Frame()
    {
        for (auto& saved : m_saved)
        {
            if (!saved.slot)
                break;
            BSScript::Variable replacement;
            replacement.type = saved.slot->type;
            replacement.data = saved.slot->data;
            saved.slot->type = saved.type;
            saved.slot->data = saved.data;
        }
    }

    [[nodiscard]] BSScript::Variable* Argument(uint32_t aIndex) const
    {
        return aIndex < m_count ? m_frame.GetStackFrameVariable(aIndex, m_page) : nullptr;
    }

    // A missing copy aborts an operation addressing the player. A world-only operation can still run.
    bool Substitute(Actor* apActor, BSScript::IVirtualMachine* apVm)
    {
        if (m_count > kArguments)
            return false;
        size_t index{};
        const auto replace = [&](BSScript::Variable* apValue) {
            if (Form(apValue) != kPlayer)
                return true;
            if (!apActor)
                return false;
            m_saved[index++] = {apValue, apValue->type, apValue->data};
            apValue->type = BSScript::Variable::kEmpty;
            apValue->data.pObj = nullptr;
            apValue->SetActor(apActor, apVm);
            return apValue->GetObject() != nullptr;
        };
        if (!replace(&m_frame.self))
            return false;
        for (uint32_t i = 0; i < m_count; ++i)
            if (!replace(Argument(i)))
                return false;
        return true;
    }

  private:
    struct Saved
    {
        BSScript::Variable* slot{};
        BSScript::Variable::Type type{};
        BSScript::Variable::Data data{};
    };
    BSScript::StackFrame& m_frame;
    uint32_t m_count, m_page;
    std::array<Saved, kArguments + 1> m_saved{};
};

BSScript::CallResult Empty(BSScript::Stack& aStack)
{
    aStack.returnValue.Clear();
    return BSScript::CallResult::kCompleted;
}
} // namespace

const ScriptCause* ActiveScript() noexcept
{
    return s_active ? &s_active->cause : nullptr;
}

void Dispatch::Initialize()
{
    const auto& version = SkyrimRuntime::Version;
    const auto module =
        GetModuleHandleW(std::format(L"skse64_{}_{}_{}.dll", version[0], version[1], version[2]).c_str());
    if (module)
    {
        m_skse = Key(module);
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(module);
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(m_skse + static_cast<uintptr_t>(dos->e_lfanew));
        m_skseEnd = m_skse + nt->OptionalHeader.SizeOfImage;
    }
    if constexpr (SkyrimRuntime::FinePaymentReturn)
    {
        const VersionDbPtr<uint8_t> fine(40659);
        if (const auto* start = fine.Get())
            m_fineReturn = start + SkyrimRuntime::FinePaymentReturn;
    }
}

std::shared_ptr<ScriptCallbacks> Dispatch::Active() const
{
    const auto input = m_input();
    return input ? input->ActiveScripts() : nullptr;
}

std::optional<ScriptCause> Dispatch::Parent(const ScriptCallbacks& aCalls) const
{
    if (s_active && s_active->calls == &aCalls)
        return s_active->cause;
    if (const auto* line = ActiveLine(); line && !line->line.judging)
        return ScriptCause{aCalls.View()->world, line->line, line->stage};
    return {};
}

uint32_t Dispatch::Handle(const ActorKey& aCopy)
{
    const auto actor = m_actors.Resolve(aCopy);
    return actor.Get() ? actor.Get()->GetHandle().handle.iBits : 0;
}

void Dispatch::Hear(const ScriptCause& aCause, ItemId aItem, int32_t aChange)
{
    const auto calls = Active();
    if (!calls || !calls->Character(*calls->View(), aCause))
        return;
    const Invocation changed{calls.get(), aCause};
    const ScopedSet<const Invocation*> scope(s_active, &changed);
    NotifyPlayerAliases(aItem, aChange);
}

void Dispatch::Show(const ScriptMenu& aMenu, const ActorKey& aTarget)
{
    if (!Active())
        return;
    const auto actor = m_actors.Resolve(aTarget);
    if (!actor.Get() || actor.Get()->IsDead() || actor.Get()->IsDisabled() || !actor.Get()->currentProcess)
        return;
    ENGINE_FUNCTION(vendor, 37383);
    ENGINE_FUNCTION(barter, 50955);
    ENGINE_FUNCTION(inventory, 51140);
    ENGINE_FUNCTION(training, 52942);
    switch (aMenu.operation)
    {
    case ScriptOp::Barter:
        vendor(actor.Get());
        barter(actor.Get());
        break;
    case ScriptOp::Inventory:
        inventory(actor.Get(), 3);
        break;
    case ScriptOp::Training:
        training(actor.Get());
        break;
    default:
        break;
    }
}

void Dispatch::Event(void* apVm, uint64_t aHandle, const BSFixedString& aEvent, void* apArgs, const void* apSender,
                     Engine::SignatureOf<104800>* apReal)
{
    const auto calls = Active();
    if (!calls)
        return apReal(apVm, aHandle, aEvent, apArgs);
    const auto sender = Key(apSender);
    const auto cause = calls->Event({aHandle, Text(aEvent), m_skse <= sender && sender < m_skseEnd}, Parent(*calls));
    if (!cause)
        return;
    const Invocation event{calls.get(), *cause};
    const ScopedSet<const Invocation*> scope(s_active, &event);
    apReal(apVm, aHandle, aEvent, apArgs);
}

void Dispatch::Query(void* apQuery, const BSScript::Variable* apSelf, const BSScript::Arguments* apArgs)
{
    const auto calls = Active();
    if (!calls)
        return;
    std::array<uint32_t, kArguments> forms{};
    const auto count = apArgs && apArgs->pData ? std::min(apArgs->size, kArguments) : 0U;
    for (uint32_t i = 0; i < count; ++i)
        forms[i] = Form(&apArgs->pData[i]);
    calls->Query(Key(apQuery), Parent(*calls), HandleOf(apSelf), std::span(forms).first(count));
}

void Dispatch::Start(const void* apQuery, BSScript::Stack* apStack)
{
    if (const auto calls = Active(); calls && apStack)
        calls->Start(Key(apQuery), Key(apStack));
}

void Dispatch::End(BSScript::Stack* apStack)
{
    // Retirement is not an action. A stack can die during a travel hold.
    if (const auto input = m_input())
        if (const auto calls = input->scripts.load())
            calls->End(Key(apStack));
}

bool Dispatch::Equal(BSScript::CodeTasklet* apTask, BSScript::Variable* apLeft, BSScript::Variable* apRight)
{
    if (!apTask || !apLeft || !apRight || !apLeft->GetObject() || !apRight->GetObject())
        return false;
    const auto calls = Active();
    return calls && calls->SamePlayer(Key(apTask->pStack), Form(apLeft), Form(apRight));
}

BSScript::CallResult Dispatch::Call(BSScript::IFunction* apFunction, BSScript::Stack** appStack, void* apLogger,
                                    BSScript::IVirtualMachine* apVm, bool aFlag, Engine::SignatureOf<104651>* apReal)
{
    const auto calls = Active();
    auto* stack = appStack ? *appStack : nullptr;
    if (!calls || !stack || !stack->pTop || !apFunction || !apVm)
        return apReal(apFunction, appStack, apLogger, apVm, aFlag);

    auto& top = *stack->pTop;
    Frame frame(top, apFunction->GetParamCount());
    const auto handle = HandleOf(&top.self);
    const auto name = Text(apFunction->GetName());
    const auto self = BSScript::IsFormHandle(handle) ? BSScript::FormIdOfHandle(handle) : 0;
    NativeCall call{Text(apFunction->GetObjectTypeName()), name, self, Form(frame.Argument(0)),
                          HandleOf(frame.Argument(3)) != 0};
    if (const auto* first = frame.Argument(0); first && first->type == BSScript::Variable::kString && first->data.s)
        call.value = first->data.s;
    const auto caller = top.pPrevious ? HandleOf(&top.pPrevious->self) : handle;
    if (call.form && (apFunction->GetName().Is("GetItemCount") || apFunction->GetName().Is("RemoveItem")))
    {
        auto* item = TESForm::GetById(call.form);
        if (!ItemBase(item))
            call.form = 0; // A specific reference or a form list has its own native semantics.
        else if (caller && !(caller >> 48) && !call.transfer && item->formID != static_cast<uint32_t>(kGold))
        {
            auto quest = BSScript::FormIdOfHandle(caller);
            if (const auto parent = calls->Stack(Key(stack)); parent && parent->line.info == quest)
                quest = parent->line.quest;
            call.watch = PlayerFilter(quest, item);
        }
    }
    const auto plan = calls->Native(Key(stack), call, caller);
    if (plan.suppress)
        return Empty(*stack);
    if (plan.open)
    {
        calls->Open(plan.cause, plan.task, plan.task == NativeTask::Training ? call.form : self);
        return Empty(*stack);
    }
    if (plan.task == NativeTask::FineCheck)
    {
        const auto view = calls->View();
        auto* faction = self ? Cast<TESFaction>(TESForm::GetById(self)) : nullptr;
        auto* player = PlayerCharacter::Get();
        if (view->host == view->local && view->balances && player && faction)
        {
            ENGINE_FUNCTION(bounty, 40641);
            stack->returnValue.Set(DirectTest::CanPay(*view, bounty(player, faction)));
            return BSScript::CallResult::kCompleted;
        }
    }
    if (plan.skill)
    {
        stack->returnValue.Set(*plan.skill);
        return BSScript::CallResult::kCompleted;
    }
    if (plan.answer)
    {
        if (plan.task == NativeTask::Perk)
            stack->returnValue.Set(*plan.answer != 0);
        else
            stack->returnValue.Set(*plan.answer);
        return BSScript::CallResult::kCompleted;
    }

    const auto view = calls->View();
    const auto* member = plan.remote ? calls->Character(*view, plan.cause) : nullptr;
    const auto* key = member && member->copy ? &*member->copy : nullptr;
    // Only an immutable registration and its strong handle are usable here. Resolve() walks the frame's registry.
    const auto ref = key && member->handle ? Reference(member->handle, nullptr, key->form) : Reference{};
    auto* actor = key && ref.Get() && m_actors.Key(ref.Get()) == *key ? ref.Get() : nullptr;
    if (plan.remote)
    {
        if (plan.task == NativeTask::Player)
        {
            if (!actor)
                return Empty(*stack);
            stack->returnValue.SetActor(actor, apVm);
            return BSScript::CallResult::kCompleted;
        }
        if (plan.task == NativeTask::Bribe)
        {
            auto* npc = self ? Cast<Actor>(TESForm::GetById(self)) : nullptr;
            if (!actor || !npc)
                return Empty(*stack);
            stack->returnValue.Set(Bribe(*npc, *actor, *member));
            return BSScript::CallResult::kCompleted;
        }
        if (!frame.Substitute(actor, apVm))
            return Empty(*stack);
    }

    const Invocation native{calls.get(), plan.cause, stack->stackId, plan.task, plan.debit, call.watch};
    const ScopedSet<const Invocation*> scope(s_active, &native);
    const auto result = apReal(apFunction, appStack, apLogger, apVm, aFlag);
    if (plan.task == NativeTask::Story &&
        (result == BSScript::CallResult::kCompleted || result == BSScript::CallResult::kInProgress))
        calls->Changed();
    if (result == BSScript::CallResult::kCompleted)
    {
        calls->Registered(handle, name, plan.cause);
        if (plan.remote && plan.task == NativeTask::Alias && Form(&stack->returnValue) == kPlayer)
        {
            if (!actor)
                return Empty(*stack);
            stack->returnValue.SetActor(actor, apVm);
        }
    }
    return result;
}

bool Dispatch::Queue(void* apVm, GuestScripts::DelayFunctor** appJob, Engine::SignatureOf<53954>* apReal)
{
    auto* job = appJob ? *appJob : nullptr;
    if (!job || !s_active || (s_active->task != NativeTask::Cast && s_active->task != NativeTask::Remove))
        return apReal(apVm, appJob);
    const auto calls = Active();
    if (!calls || s_active->calls != calls.get() || job->stackId != s_active->stack)
        return apReal(apVm, appJob);
    const auto key = Key(job);
    calls->Queue(key, DelayedScript{job->stackId, s_active->cause, s_active->debit, s_active->watch});
    const bool queued = apReal(apVm, appJob);
    if (!queued)
        calls->Queue(key, {});
    return queued;
}

BSScript::Variable* Dispatch::CastSpell(GuestScripts::DelayFunctor* apJob, BSScript::Variable* apResult,
                                        Engine::SignatureOf<55744>* apReal)
{
    const auto input = m_input();
    const auto calls = input ? input->scripts.load() : nullptr;
    if (!calls || !apJob)
        return apReal(apJob, apResult);
    const auto delayed = calls->Run(Key(apJob), apJob->stackId);
    if (!delayed)
        return apReal(apJob, apResult);
    if (!input->CanAct() || !calls->Character(*calls->View(), delayed->cause))
        return new (apResult) BSScript::Variable();
    const Invocation casting{calls.get(), delayed->cause};
    const ScopedSet<const Invocation*> scope(s_active, &casting);
    return apReal(apJob, apResult);
}

BSScript::Variable* Dispatch::Remove(RemoveItemFunctor* apJob, BSScript::Variable* apResult,
                                     Engine::SignatureOf<56098>* apReal)
{
    const auto input = m_input();
    const auto calls = input ? input->scripts.load() : nullptr;
    if (!calls || !apJob)
        return apReal(apJob, apResult);
    const auto delayed = calls->Run(Key(apJob), apJob->job.stackId);
    if (!delayed)
        return apReal(apJob, apResult);
    if (!input->CanAct())
        return new (apResult) BSScript::Variable();
    const Invocation removing{calls.get(), delayed->cause};
    const ScopedSet<const Invocation*> scope(s_active, &removing);
    if (!delayed->debit)
        return apReal(apJob, apResult);
    calls->Removed(delayed->cause, ItemId{apJob->item}, apJob->count, false, delayed->watch);
    // The return buffer is uninitialized. Skyrim still resumes its waiting stack once.
    return new (apResult) BSScript::Variable();
}

bool Dispatch::Fine(TESObjectREFR* apFrom, TESObjectREFR* apTo, uint32_t aCount, const void* apCaller)
{
    if (!m_fineReturn || apCaller != m_fineReturn || apTo || apFrom != PlayerCharacter::Get())
        return false;
    const auto calls = Active();
    if (!calls)
        return false;
    const auto view = calls->View();
    if (view->local == view->host)
        calls->Removed(Parent(*calls).value_or(ScriptCause{view->world}), kGold, aCount, true);
    return true;
}
} // namespace Coop::Native

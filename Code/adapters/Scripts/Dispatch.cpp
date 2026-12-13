#include <Forms/TESFaction.h>
#include <Forms/TESQuest.h>
#include <Forms/TESRace.h>
#include <Functions/Actor.h>
#include <Functions/Interface.h>
#include <Functions/References.h>
#include <Misc/GameVM.h>
#include <Misc/ScriptJobs.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <RuntimeVersion.h>
#include <ScopedSet.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Dialogue/Conversations.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Quests/Story.h>
#include <adapters/Saves/FormState.h>
#include <adapters/Saves/Progress.h>
#include <adapters/Scenes/Capture.h>
#include <adapters/Scripts/Arguments.h>
#include <adapters/Scripts/Body.h>
#include <adapters/Scripts/Dispatch.h>
#include <adapters/Scripts/Filters.h>
#include <adapters/Scripts/Rewards.h>
#include <adapters/Travel/PlayerTravel.h>
#include <algorithm>
#include <array>
#include <bit>
#include <core/ProfileTypes.h>
#if COOP_TEST_HARNESS
#include <adapters/Scripts/ScriptObserver.h>
#endif
#include <new>
#include <scripts/DirectTypes.h>
#include <spdlog/spdlog.h>
#include <utility>
#include <vector>
#include <Values/WorldVisual.h>

namespace Coop::Native
{
namespace
{
struct Invocation
{
    const ScriptCallbacks* calls{};
    ScriptCause cause;
    uint32_t stack{};
    const NativePlan* plan{}; // Borrowed only while the native is constructing its job.
    WatchedItem watch;
    ScreenCapture* message{};
    bool playerMove{};
};
thread_local const Invocation* s_active;
thread_local const BSScript::StackFrame* s_soloCaller;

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

bool StatSignature(BSScript::IFunction& aFunction, StatKind aKind)
{
    using Value = BSScript::Variable;
    const auto count = aKind == StatKind::Increment ? 2U : 1U;
    if (!aFunction.GetIsStatic() || aFunction.GetParamCount() != count ||
        aFunction.GetReturnType().type != (aKind == StatKind::Query ? Value::kInteger : Value::kEmpty))
        return false;
    for (uint32_t i = 0; i < count; ++i)
    {
        BSFixedString name;
        Value::Type type{};
        aFunction.GetParam(i, name, type);
        if (type != (i == 0 && aKind != StatKind::Achievement ? Value::kString : Value::kInteger))
            return false;
    }
    return true;
}

struct Classification
{
    NativeKind kind;
    uint32_t callback{};
};

std::optional<Classification> Classify(BSScript::IFunction& aFunction, uintptr_t aImage, uintptr_t aEnd)
{
    // Bounded per-thread cache. Verify pooled names too in case the VM reuses an address after a load.
    struct Entry
    {
        const BSScript::IFunction* function{};
        const char* type{};
        const char* name{};
        const void* callback{};
        Classification result;
    };
    static thread_local std::array<Entry, 256> entries{};
    auto& entry = entries[(Key(&aFunction) >> 4) % entries.size()];
    const auto* type = aFunction.GetObjectTypeName().AsAscii();
    const auto* name = aFunction.GetName().AsAscii();
    // A plugin need not have Skyrim's +0x50 layout. Neither its table nor its callback can
    // opt in to routing with a familiar class and function name.
    const auto table = *reinterpret_cast<const uintptr_t*>(&aFunction);
    if (!NativeKind::InImage(table, aImage, aEnd) || !aFunction.GetIsNative())
        return {};
    const void* callback = static_cast<const BSScript::NativeFunction&>(aFunction).pFunction;
    if (!NativeKind::InImage(Key(callback), aImage, aEnd))
        return {};
    if (entry.function != &aFunction || entry.type != type || entry.name != name || entry.callback != callback)
    {
        unsigned long long id{};
        VersionDb::Get().FindIdByOffset(Key(callback) - aImage, id);
        entry = {&aFunction, type, name, callback,
                 {NativeKind{type ? type : "", name ? name : ""}, static_cast<uint32_t>(id)}};
        auto& stat = entry.result.kind.stat;
        if (stat != StatKind::None && !StatSignature(aFunction, stat))
            stat = StatKind::None;
    }
    return entry.result;
}

constexpr uint32_t kArguments = 16;
constexpr uint32_t kPlayer = 0x14;

// Own the displaced script values until the native has copied them. No process-wide player switch.
class Frame : public ScriptArguments
{
  public:
    using ScriptArguments::ScriptArguments;
    NO_COPY_MOVE(Frame);
    ~Frame()
    {
        for (const auto& saved : m_saved)
        {
            BSScript::Variable replacement;
            replacement.type = saved.slot->type;
            replacement.data = saved.slot->data;
            saved.slot->type = saved.type;
            saved.slot->data = saved.data;
        }
    }

    // A missing copy aborts an operation addressing the player. A world-only operation can still run.
    bool Substitute(Actor* apActor, BSScript::IVirtualMachine* apVm, uint32_t aFrom = kPlayer, bool aSelfOnly = false)
    {
        const auto replace = [&](BSScript::Variable* apValue) {
            if (Form(apValue) != aFrom)
                return true;
            if (!apActor)
                return false;
            m_saved.push_back({apValue, apValue->type, apValue->data});
            apValue->type = BSScript::Variable::kEmpty;
            apValue->data.pObj = nullptr;
            apValue->SetActor(apActor, apVm);
            return apValue->GetObject() != nullptr;
        };
        if (!replace(&m_frame.self))
            return false;
        if (aSelfOnly)
            return true;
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
    std::vector<Saved> m_saved;
};

StoryReward ReadAward(Frame& aFrame, Award aKind)
{
    using enum Award;
    using Value = BSScript::Variable;
    const auto* first = aFrame.Argument(0);
    const auto* second = aFrame.Argument(1);
    if (!first)
        return {};
    StoryReward reward{aKind};
    if (first->type == Value::kString && first->data.s)
        reward.name = first->data.s;
    else if (first->type == Value::kInteger)
        reward.count = first->data.i;
    else
        reward.form = Form(first);

    if (aKind == AdvanceSkill || aKind == ModActorValue || aKind == ForceActorValue)
    {
        if (!second || second->type != Value::kFloat)
            return {};
        reward.amount = second->data.f;
    }
    if (aKind == IncrementSkillBy || aKind == SetFactionRank)
    {
        if (!second || second->type != Value::kInteger)
            return {};
        reward.count = second->data.i;
    }
    if (aKind == AddSpell && second && second->type == Value::kBoolean)
        reward.verbose = second->data.b;
    return reward;
}

RewardSource SourceOf(const ScriptCallbacks& aCalls, uint64_t aCaller, uint32_t aSelf)
{
    RewardSource source{aSelf};
    if ((aCaller >> 48) == 2)
    {
        source.body = true; // An active effect's handle names the actor in its low word.
        return source;
    }
    const auto id = BSScript::FormIdOfHandle(aCaller);
    const auto* form = id ? TESForm::GetById(id) : nullptr;
    // The low word of an alias handle names its quest. INFO and SCEN also own story fragments.
    source.questFragment = !(aCaller >> 48) && form &&
                           (form->formType == FormType::Quest || form->formType == FormType::TopicInfo ||
                            form->formType == FormType::Scene);
    if (form && form->formType == FormType::Reference)
        form = static_cast<const TESObjectREFR*>(form)->baseForm;
    if (form)
    {
        source.body = form->formType == FormType::Quest && aCalls.BodyQuest(id);
        source.equipment = form->formType == FormType::Armor || form->formType == FormType::Weapon;
    }
    return source;
}

// Placements, gifts and stats use the same 104851 wait as 104651. Only the current Skyrim VM has this layout.
bool BeginWait(BSScript::IVirtualMachine* apVm, WaitingStack aStack)
{
    const auto* game = GameVM::Get();
    if (!game || !apVm || game->virtualMachine != apVm || !aStack.number)
        return false;
    reinterpret_cast<BSScript::VirtualMachine*>(apVm)->WaitOnLatent(aStack.number);
    return true;
}

BSScript::CallResult Empty(BSScript::Stack& aStack)
{
    aStack.returnValue.Clear();
    return BSScript::CallResult::kCompleted;
}
} // namespace

const ScriptCause* ActiveScript() noexcept
{
    return s_active ? &s_active->cause : ActiveStory();
}

bool Dispatch::Box(const MessageText* apText, IMessageBoxCallback* apCallback, const MessageButtons* apButtons)
{
    return s_active && s_active->message && s_active->message->Box(apText, apCallback, apButtons);
}

bool Dispatch::Notice(const char* apText)
{
    return s_active && s_active->message && s_active->message->Notice(apText);
}

bool SoloCounterWriter()
{
    // Only inspected during a write. Follow this call's live frames, including helpers below the event.
    for (const auto* frame = s_soloCaller; frame; frame = frame->pPrevious)
    {
        const auto name = frame->pFunction ? Text(frame->pFunction->GetName()) : std::string_view{};
        if (ScriptEvent{HandleOf(&frame->self), name}.PersonalFrame())
            return true;
    }
    return false;
}

void Dispatch::Initialize()
{
    const auto module = GetModuleHandleW(nullptr);
    if (module)
    {
        m_image = Key(module);
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(module);
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(m_image + static_cast<uintptr_t>(dos->e_lfanew));
        m_imageEnd = m_image + nt->OptionalHeader.SizeOfImage;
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
    if (const auto* story = ActiveStory(); story && story->world == aCalls.View()->world)
        return *story;
    if (const auto* line = ActiveLine(); line && !line->line.judging)
        return ScriptCause{aCalls.View()->world, line->line, line->stage};
    return {};
}

uint32_t Dispatch::Handle(const ActorKey& aCopy)
{
    const auto actor = m_actors.Resolve(aCopy);
    return actor.Get() ? actor.Get()->GetHandle().handle.iBits : 0;
}

bool Dispatch::Apply(const StoryReward& aReward, bool aQuiet, std::shared_ptr<std::atomic_bool> aCompleted)
{
    const auto calls = Active();
    if (!calls)
        return false;
    const auto view = calls->View();
    const auto local = std::ranges::find(view->party, view->local, &ScriptMember::player);
    if (local == view->party.end())
        return false;

    // Query and Start carry this owner through the worker handoff. The guest runs only this
    // native, never the story stack that produced it.
    ScriptCause cause{view->world};
    cause.line.player = view->local;
    cause.line.character = local->body;
    cause.personal = true;
    cause.quiet = aQuiet;
    const Invocation native{calls.get(), cause};
    const ScopedSet<const Invocation*> scope(s_active, &native);
    return QueueReward(aReward, aQuiet, std::move(aCompleted));
}

bool Dispatch::RunStat(const PlayerStat& aCall, std::shared_ptr<StatCompletion> aResult)
{
    const auto calls = Active();
    const auto method = std::ranges::find(kStatNatives, aCall.kind, &StatNative::kind);
    const auto* game = GameVM::Get();
    auto* vm = game ? game->virtualMachine : nullptr;
    if (!calls || !vm || method == kStatNatives.end())
        return false;
    const auto view = calls->View();
    if (view->local == view->host || view->party.empty() || view->party.front().body != aCall.body)
        return false;

    // A local plugin can replace a native. Require the same engine binding and signature here as on the host.
    BSScript::ObjectTypeInfo* type{};
    const bool found = vm->GetScriptObjectType1(BSFixedString("Game"), &type);
    auto* fn = found && type ? type->GetFunction(method->name) : nullptr;
    const auto native = fn ? Classify(*fn, m_image, m_imageEnd) : std::nullopt;
    if (type)
        type->DecRef();
    if (!native || native->kind.stat != aCall.kind)
        return false;

    ScriptCause cause{view->world};
    cause.line.player = view->local;
    cause.line.character = aCall.body;
    cause.personal = true;
    cause.guestStat = aCall.kind;
    const Invocation local{calls.get(), cause};
    const ScopedSet<const Invocation*> scope(s_active, &local);
    return QueueStat(*vm, BSFixedString(method->name), aCall, std::move(aResult));
}

std::string Dispatch::ReadStats()
{
    std::string stats;
    if (Active() && !FormState::SaveGlobal(kMiscStats, stats))
        SignalProgress(); // Retry with ordinary character publication.
    return stats;
}

void Dispatch::ReturnNumber(WaitingStack aStack, std::optional<int32_t> aValue)
{
    const auto* game = GameVM::Get();
    auto* vm = game ? game->virtualMachine : nullptr;
    if (!vm || Key(vm) != aStack.vm)
        return;
    BSScript::Variable result;
    if (aValue)
        result.Set(*aValue);
    vm->ReturnToStack(aStack.number, aStack.instance, result);
}

void Dispatch::Stage(const ScriptCause& aCause, const StageRequest& aStage)
{
    const auto calls = Active();
    if (!calls || calls->View()->local != calls->View()->host || !calls->BodyQuest(aStage.source) ||
        calls->BodyQuest(aStage.quest) || !ReferencesQuest(aStage.source, aStage.quest))
        return;
    auto* form = TESForm::GetById(aStage.quest);
    auto* quest = form && form->formType == FormType::Quest ? static_cast<TESQuest*>(form) : nullptr;
    const auto* stage = quest && !quest->IsDeleted() ? quest->GetStage(aStage.stage) : nullptr;
    if (!stage || (!quest->IsStopped() && (quest->currentStage == aStage.stage ||
        (stage->IsDone() && !(quest->flags & TESQuest::AllowRepeatStages)))) || Active() != calls)
        return;
    const Invocation story{calls.get(), aCause};
    const ScopedSet<const Invocation*> scope(s_active, &story);
    if (quest->SetStage(aStage.stage))
        calls->Changed();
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

bool Dispatch::Show(const ScriptMenu& aMenu, const ActorKey& aTarget)
{
    if (!Active())
        return true; // A travel or exit hold discards the order.
    const auto actor = m_actors.Resolve(aTarget);
    if (!actor.Get() || actor.Get()->IsDead() || actor.Get()->IsDisabled() || !actor.Get()->currentProcess)
        return false;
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
    return true;
}

void Dispatch::Event(void* apVm, uint64_t aHandle, const BSFixedString& aEvent, void* apArgs, const void* apSender,
                     Engine::SignatureOf<104800>* apReal)
{
    const auto calls = Active();
    if (!calls)
        return apReal(apVm, aHandle, aEvent, apArgs);
    const auto plugin = ScriptEvent::Plugin(Key(apSender), m_image, m_imageEnd);
    const auto cause = calls->Event({aHandle, Text(aEvent), plugin}, Parent(*calls));
    if (!cause)
        return;
    const Invocation event{calls.get(), *cause};
    const ScopedSet<const Invocation*> scope(s_active, &event);
    apReal(apVm, aHandle, aEvent, apArgs);
}

void Dispatch::Query(void* apQuery, const BSScript::Variable* apSelf, const BSScript::Arguments* apArgs,
                     const BSFixedString* apName)
{
    const auto calls = Active();
    if (!calls)
        return;
    const auto count = apArgs && apArgs->pData ? apArgs->size : 0U;
    std::array<uint32_t, kArguments> local{};
    std::vector<uint32_t> extra;
    if (count > local.size())
        extra.resize(count);
    const auto forms = extra.empty() ? std::span<uint32_t>{local}.first(count) : std::span<uint32_t>{extra};
    for (uint32_t i = 0; i < count; ++i)
        forms[i] = Form(&apArgs->pData[i]);
    calls->Query(Key(apQuery), Parent(*calls), HandleOf(apSelf), forms, apName ? Text(*apName) : std::string_view{});
}

void Dispatch::Discard(const void* apQuery)
{
    if (const auto input = m_input())
        if (const auto calls = input->scripts.load())
            calls->Discard(Key(apQuery));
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
    const auto left = Form(apLeft);
    const auto right = Form(apRight);
    if (left == right || (left != kPlayer && right != kPlayer))
        return false;
    const auto calls = Active();
    return calls && calls->SamePlayer(Key(apTask->pStack), left, right);
}

namespace
{
struct MethodKind
{
    bool equipment{}, helper{};
    std::optional<BodyDrop> problem;
};

MethodKind ClassifyMethod(BSScript::IFunction& aFunction, const BSScript::ObjectTypeInfo* apType)
{
    // No borrowed string survives a call. Invalidate a recycled function on a changed receiver or pooled name.
    struct Entry
    {
        BSScript::IFunction* function{};
        const BSScript::ObjectTypeInfo* type{};
        const char* name{};
        uint32_t count{};
        MethodKind kind;
    };
    static thread_local std::array<Entry, 256> entries{};
    auto& entry = entries[(Key(&aFunction) >> 4) % entries.size()];
    const auto* name = aFunction.GetName().AsAscii();
    const auto count = aFunction.GetParamCount();
    if (entry.function == &aFunction && entry.type == apType && entry.name == name && entry.count == count)
        return entry.kind;
    const ScriptMethod method{Text(aFunction.GetObjectTypeName()), name ? name : ""};
    MethodKind kind{method.Equipment()};
    if (apType && method.Helper())
        for (const auto* type = apType->pParent; type; type = type->pParent)
            if (type->name.Is("Quest"))
            {
                kind.helper = true;
                const BodySignature signature{
                    count, apType->namedStateCount != 0, aFunction.GetReturnType().type != BSScript::Variable::kEmpty,
                    aFunction.GetIsStatic() || aFunction.GetIsNative() || !apType->name.Is(method.type) ||
                        aFunction.GetFunctionType() != BSScript::FunctionType::kNormal};
                kind.problem = signature.Problem();
                break;
            }
    entry = {&aFunction, apType, name, count, kind};
    return kind;
}

bool RunHere(ScriptCallbacks& aCalls, BSScript::IFunction& aFunction, BSScript::StackFrame& aTop,
             BSScript::Stack& aStack, BSScript::IVirtualMachine& aVm)
{
    const Profile::ActorCalls::Measure timer(Profile::ActorCalls::scriptMethod);
    const auto* object = aTop.self.GetObject();
    const auto kind = ClassifyMethod(aFunction, object ? object->pType : nullptr);
    if (!aTop.pPrevious)
    {
        if (!kind.equipment)
            return true;
        ScriptArguments args(aTop, aFunction.GetParamCount());
        return aCalls.View()->DeliverEquipment(args.FirstForm());
    }
    if (!kind.helper)
        return true;
    const auto quest = Form(&aTop.self);
    if (!aCalls.BodyQuest(quest))
        return true;
    const auto caller = HandleOf(&aTop.pPrevious->self);
    if (!(caller >> 48) && BSScript::FormIdOfHandle(caller) == quest)
        return true;
    auto invocation = aCalls.Native(Key(&aStack), caller);
    if (invocation.cause.personal)
    {
        const auto* owner = aCalls.Character(*invocation.view, invocation.cause);
        if (owner && owner->player == invocation.view->local && !owner->travelling)
            return true;
        aCalls.Dropped(BodyDrop::Owner);
        return false;
    }
    auto problem = kind.problem;
    const auto count = aFunction.GetParamCount();
    ScriptArguments args(aTop, count);
    BodyMethod method{quest, std::string(Text(aFunction.GetObjectTypeName())),
                      std::string(Text(aFunction.GetName())), {}};
    // Even an unsupported parameter can precede the copy that identifies the recipient.
    for (uint32_t i = 0; i < count; ++i)
    {
        const auto* value = args.Argument(i);
        if (!value)
        {
            aCalls.Dropped(BodyDrop::Argument);
            return false;
        }
        if (problem && !value->GetObject())
            continue;
        switch (value->type)
        {
        case BSScript::Variable::kInteger:
            method.arguments.push_back({ArgumentKind::Integer, std::bit_cast<uint32_t>(value->data.i)});
            break;
        case BSScript::Variable::kBoolean:
            method.arguments.push_back({ArgumentKind::Boolean, value->data.b ? 1u : 0u});
            break;
        case BSScript::Variable::kFloat:
            method.arguments.push_back({ArgumentKind::Float, std::bit_cast<uint32_t>(value->data.f)});
            break;
        default:
            if (const auto bad = invocation.CheckActor(Form(value)))
            {
                if (*bad == BodyDrop::Owner)
                {
                    aCalls.Dropped(BodyDrop::Owner);
                    return false;
                }
                if (!problem)
                    problem = bad;
            }
            else if (!problem)
                method.arguments.push_back({ArgumentKind::Player});
            break;
        }
    }
    if (problem)
        method.arguments.clear();
    if (!aCalls.InvokeBody(invocation.cause, method, problem))
        return false;
    if (problem)
        return true;
    for (uint32_t i = 0; i < count; ++i)
        if (method.arguments[i].kind == ArgumentKind::Player && Form(args.Argument(i)) != kPlayer)
        {
            if (!PlayerCharacter::Get())
                return false;
            args.Argument(i)->SetActor(PlayerCharacter::Get(), &aVm);
        }
    SignalProgress();
    return true;
}
} // namespace

BSScript::CallResult Dispatch::Method(BSScript::IFunction* apFunction, BSScript::Stack** appStack, void* apLogger,
                                      BSScript::IVirtualMachine* apVm, bool aFlag, Engine::SignatureOf<105466>* apReal)
{
    auto* stack = appStack ? *appStack : nullptr;
    auto* top = stack ? stack->pTop : nullptr;
    if (top && apFunction && apVm)
        if (const auto calls = Active(); calls && !RunHere(*calls, *apFunction, *top, *stack, *apVm))
            return Empty(*stack);
    return apReal(apFunction, appStack, apLogger, apVm, aFlag);
}

BSScript::CallResult Dispatch::Call(BSScript::IFunction* apFunction, BSScript::Stack** appStack, void* apLogger,
                                    BSScript::IVirtualMachine* apVm, bool aFlag, Engine::SignatureOf<104651>* apReal)
{
    const auto input = m_input();
    const auto calls = input ? input->ActiveScripts() : nullptr;
    auto* stack = appStack ? *appStack : nullptr;
    if (!input && stack && stack->pTop)
    {
        // Solo has no routing view. Borrow only for the synchronous native, never through a VM wait.
        const ScopedSet<const BSScript::StackFrame*> caller(s_soloCaller, stack->pTop->pPrevious);
        return apReal(apFunction, appStack, apLogger, apVm, aFlag);
    }
    if (!calls || !stack || !stack->pTop || !apFunction || !apVm)
        return apReal(apFunction, appStack, apLogger, apVm, aFlag);

    const auto nativeKind = Classify(*apFunction, m_image, m_imageEnd);
    if (!nativeKind)
        return apReal(apFunction, appStack, apLogger, apVm, aFlag);
    const auto& [kind, callback] = *nativeKind;
    auto& top = *stack->pTop;
    Frame frame(top, apFunction->GetParamCount());
    const auto handle = HandleOf(&top.self);
    const auto self = BSScript::IsFormHandle(handle) ? BSScript::FormIdOfHandle(handle) : 0;
    const auto caller = top.pPrevious ? HandleOf(&top.pPrevious->self) : handle;
    const auto invocation = calls->Native(Key(stack), caller);
    const auto& view = invocation.view;
    NativeCall call{kind, self};
    if (kind.task == NativeTask::Inventory)
    {
        const auto* receiver = self ? Cast<Actor>(TESForm::GetById(self)) : nullptr;
        call.teammate = receiver && (receiver->flags1 & Actor::kPlayerTeammate) != 0;
        call.forceInventory = frame.Flag(0);
    }
    if (kind.task == NativeTask::Story && self)
        call.bodyQuest = calls->BodyQuest(self);
    if (kind.weather && *kind.weather != WeatherAction::Release)
    {
        call.overrideWeather = frame.Flag(0);
        call.accelerate = *kind.weather == WeatherAction::Set && frame.Flag(1);
    }
    if (kind.target)
        call.target = Form(frame.Argument(kind.target));
    const bool items = kind.task == NativeTask::Remove || kind.task == NativeTask::Add ||
                       (kind.task == NativeTask::Count && !kind.gold);
    if (items || kind.task == NativeTask::Training || kind.relationship)
        call.form = frame.FirstForm();
    if (items && call.form)
    {
        if (kind.task == NativeTask::Remove)
        {
            const auto to = HandleOf(frame.Argument(3));
            // A supplied but invalid target must never turn a transfer into a party price.
            if (to)
                call.destination = BSScript::IsFormHandle(to) && BSScript::FormIdOfHandle(to)
                                       ? BSScript::FormIdOfHandle(to)
                                       : UINT32_MAX;
        }
        auto* item = TESForm::GetById(call.form);
        if (!ItemBase(item))
            call.form = 0; // A specific reference or a form list has its own native semantics.
        else if (caller && !(caller >> 48) && !call.destination && kind.task != NativeTask::Add &&
                 item->formID != static_cast<uint32_t>(kGold))
        {
            auto quest = BSScript::FormIdOfHandle(caller);
            if (invocation.cause.line.info == quest)
                quest = invocation.cause.line.quest;
            call.watch = PlayerFilter(quest, item);
        }
    }
    // 54661 adds missing clothes directly through 16053. There is no delayed AddItem job to observe.
    if (callback == 54661 && top.pPrevious)
    {
        const auto form = frame.FirstForm();
        const auto* armor = form && form < 0xff000000 ? TESForm::GetById(form) : nullptr;
        if (armor && armor->formType == FormType::Armor)
        {
            call.kind.task = NativeTask::Dress;
            call.form = form;
            call.preventRemoval = frame.Flag(1);
        }
    }
    if ((call.kind.task == NativeTask::Add || call.kind.task == NativeTask::Dress) && top.pPrevious)
        call.origin = SourceOf(*calls, caller, self);
    const auto plan = invocation.Plan(call);
    if (plan.task == NativeTask::Gift && (plan.remote || plan.suppress))
    {
        const auto* list = frame.Argument(1);
        const GiftOffer offer{.filter = Form(list),
                              .giving = frame.Flag(0),
                              .showStolen = frame.Flag(2),
                              .useFavorPoints = frame.Flag(3)};
        const WaitingStack waiting{stack->stackId, Key(stack), Key(apVm)};
        if (plan.suppress || input->ActiveScripts() != calls || !list || (!offer.filter && list->GetObject()) ||
            !BeginWait(apVm, waiting))
        {
            stack->returnValue.Set(int32_t{});
            return BSScript::CallResult::kCompleted;
        }
        if (calls->WaitForGift(waiting, plan.cause, self, offer) == ScriptPost::Refused)
            ReturnNumber(waiting, 0);
        return BSScript::CallResult::kInProgress;
    }
    if (kind.stat != StatKind::None && (plan.remote || plan.suppress))
    {
        const bool query = kind.stat == StatKind::Query;
        const auto fallback = [&] {
            if (!query)
                return Empty(*stack);
            stack->returnValue.Set(int32_t{});
            return BSScript::CallResult::kCompleted;
        };
        if (plan.suppress || input->ActiveScripts() != calls)
            return fallback();
        PlayerStat request{kind.stat};
        if (kind.stat != StatKind::Achievement)
            request.name = frame.Text();
        if (!query)
        {
            const auto* amount = frame.Argument(kind.stat == StatKind::Increment ? 1U : 0U);
            if (!amount || amount->type != BSScript::Variable::kInteger)
                return fallback();
            request.amount = amount->data.i;
        }
        const WaitingStack waiting{stack->stackId, Key(stack), Key(apVm)};
        if (!BeginWait(apVm, waiting))
            return fallback();
        if (calls->WaitForStat(waiting, plan.cause, std::move(request)) == ScriptPost::Refused)
            ReturnNumber(waiting, query ? std::optional<int32_t>{0} : std::nullopt);
        return BSScript::CallResult::kInProgress;
    }
    if (plan.weather)
        input->CastWeather(*plan.weather);
    // A new guest query can still show a local box or a formatted HUD notice. A lost body cannot.
    if (plan.suppress && (plan.cause.personal || !ScreenCapture::IsMessage(callback)))
    {
        // Quest.SetStage is a script wrapper around SetCurrentStageID.
        if (plan.task == NativeTask::Story && kind.stage && invocation.cause.personal && !call.bodyQuest &&
            input->CanAct())
        {
            auto* source = top.pPrevious;
            if (source && Form(&source->self) == self)
                source = source->pPrevious;
            const auto* index = frame.Argument(0);
            if (source && index && index->type == BSScript::Variable::kInteger)
                calls->RequestStage(invocation.cause, Form(&source->self), self, frame.Number(0));
        }
        return Empty(*stack);
    }
    // Observe dispatch, including methods with their own relay. The worker can prove NPC registration
    // from the published copy list. Neither a temporary form ID nor an argument implies host ownership.
    if (self && self != kPlayer && view->local != view->host && plan.cause.personal && !plan.remote &&
        plan.cause.line.player == view->local && input->CanAct())
    {
        const auto copy = m_actors.GuestCopy(self, true);
        if (copy && copy->world == view->world && copy->registration)
            CountPersonalNpcCall(Text(apFunction->GetObjectTypeName()), Text(apFunction->GetName()));
    }
    if (kind.race && self == kPlayer && plan.cause.personal && top.pPrevious && calls->BodyQuest(caller))
    {
        auto* owner = top.pPrevious->self.GetObject();
        auto* player = PlayerCharacter::Get();
        auto* target = frame.Argument(0);
        if (owner && target && player && player->race)
        {
            // The two tracking scripts in the transferred ESS may still name the host's original race.
            auto beast = Form(owner->GetVariable("::WerewolfBeastRace_var"));
            if (!beast)
                beast = Form(owner->GetVariable("::VampireLordRace_var"));
            const auto requested = Form(target);
            const auto race = calls->Race(plan.cause.line.character, beast, player->race->formID, requested);
            if (race != requested)
            {
                auto* original = TESForm::GetById(race);
                if (!original || original->formType != FormType::Race || original->IsDeleted())
                    return Empty(*stack);
                target->SetForm(original, apVm);
                if (!target->GetObject())
                    return Empty(*stack);
            }
        }
    }
    if (kind.disable && plan.cause.personal && view->local != view->host && input->CanAct() &&
        calls->DisablePlaced({stack->stackId, Key(stack), Key(apVm)}, self))
        return Empty(*stack);
    if ((callback == 56203 || callback == 56204) && view->local != view->host && self == kPlayer)
    {
        ScriptPlacement what{frame.FirstForm()};
        if (callback == 56204)
        {
            if (HandleOf(frame.Argument(2)))
                return Empty(*stack); // A supplied encounter zone cannot be treated as the default zone.
            what.actor = true;
            what.level = frame.Number(1);
        }
        else
        {
            what.count = frame.Number(1);
            what.persistent = frame.Flag(2);
            what.disabled = frame.Flag(3);
        }
        const auto request = invocation.Place(self, what);
        if (!request || !input->CanAct() || input->ActiveScripts() != calls)
            return Empty(*stack);
        const WaitingStack waiting{stack->stackId, Key(stack), Key(apVm)};
        if (!BeginWait(apVm, waiting))
            return Empty(*stack);
        // Shutdown can win between the VM wait and the post. A replaced VM owns no such return.
        if (calls->WaitForPlacement(waiting, *request) == ScriptPost::Refused)
            apVm->ReturnToStack(waiting.number, waiting.instance, BSScript::Variable{});
        return BSScript::CallResult::kInProgress;
    }
    // 56199 normally queues a post-render MoveToFunctor. Only intercept a registered guest NPC copy.
    // Player movement (including a story trip) retains its separate travel path.
    if (callback == 56199 && self != kPlayer)
        if (const auto copy = m_actors.GuestCopy(self, true))
        {
            const auto marker = frame.FirstForm();
            const auto move = invocation.MoveCopy(*copy, marker, {frame.Scalar(1), frame.Scalar(2), frame.Scalar(3)},
                                                  frame.Flag(4), m_actors.GuestCopy(marker, false));
            if (move && input->CanAct())
                input->MoveNpc(*move);
            else
                CountIgnored(IgnoredMove::Marker);
            return Empty(*stack);
        }
    if (plan.task == NativeTask::Dress && plan.items)
    {
        if (input->ActiveScripts() == calls)
            calls->Dress(plan);
        return Empty(*stack);
    }
    if (callback == 54732 || callback == 55380 || callback == 56199)
    {
        const uint32_t target = callback == 55380 ? frame.FirstForm() : self;
        const auto part = SceneSource{plan.cause}.Part(*view, target, callback == 56199);
        if (part == PlayerPart::Ignore)
            return Empty(*stack);
        if (part != PlayerPart::Original)
        {
            const auto screens = input->screens.load();
            if (!input->CanAct() || (callback != 56199 && !screens))
                return Empty(*stack);
            Invocation native{calls.get(), plan.cause, stack->stackId, &plan};
            native.playerMove = callback == 56199;
            const ScopedSet<const Invocation*> scope(s_active, &native);
            const SceneSource source{plan.cause, caller};
            if (native.playerMove)
            {
                // 56199 creates the job. Its target marker must not change with the mover.
                if (part == PlayerPart::Guest)
                {
                    const auto* member = calls->Character(*view, plan.cause);
                    if (!member || !member->copy || !member->handle)
                        return Empty(*stack);
                    const Reference mover(member->handle, nullptr, member->copy->form);
                    if (!mover.Get() || m_actors.Key(mover.Get()) != *member->copy ||
                        !frame.Substitute(mover.Get(), apVm, target, true))
                        return Empty(*stack);
                }
                else if (target != kPlayer && !frame.Substitute(PlayerCharacter::Get(), apVm, target, true))
                    return Empty(*stack);
                return apReal(apFunction, appStack, apLogger, apVm, aFlag);
            }

            ScreenEffect effect = callback == 54732 ? ScreenEffect{.op = ScreenOp::Idle, .form = frame.FirstForm()}
                                                    : ScreenEffect{.op = ScreenOp::Animation, .text = frame.Text(1)};
            if (part == PlayerPart::Guest)
            {
                // A synchronous VM call can observe admission here, before the guest performs the idle.
                const bool accepted = screens->Post(source, std::move(effect));
                if (callback == 54732)
                {
                    stack->returnValue.Set(accepted);
                    return BSScript::CallResult::kCompleted;
                }
                return Empty(*stack);
            }
            if (target != kPlayer && !frame.Substitute(PlayerCharacter::Get(), apVm, target))
                return Empty(*stack);
            const auto result = apReal(apFunction, appStack, apLogger, apVm, aFlag);
            if (part == PlayerPart::Party && result == BSScript::CallResult::kCompleted && input->CanAct() &&
                (callback != 54732 ||
                 (stack->returnValue.type == BSScript::Variable::kBoolean && stack->returnValue.data.b)))
                screens->Post(source, std::move(effect));
            return result;
        }
    }
    if (ScriptQuestion::Recognizes(plan.task))
    {
        const auto answer = Question(*calls, *view, plan, self, Form(frame.Argument(0)), *stack, apVm);
        if (answer)
            return *answer;
    }
    if (callback >= 55255 && callback <= 55949)
    {
        if (const auto screens = input->screens.load(); screens && input->ActiveScripts() == calls)
        {
            ScreenCapture capture{*input, *screens, {plan.cause, caller}, {stack->stackId, Key(stack)}};
            switch (capture.Read(callback, *view, frame, self))
            {
            case ScreenPath::Original:
                if (ScreenCapture::IsMessage(callback))
                    return apReal(apFunction, appStack, apLogger, apVm, aFlag);
                break;
            case ScreenPath::Posted:
                return Empty(*stack);
            case ScreenPath::Format:
            {
                const Invocation native{calls.get(), plan.cause, stack->stackId, &plan, {}, &capture};
                const ScopedSet<const Invocation*> scope(s_active, &native);
                const auto result = apReal(apFunction, appStack, apLogger, apVm, aFlag);
                if (capture.refused && input->scripts.load() == calls &&
                    apVm->IsWaitingOnLatent(capture.stack.number))
                {
                    BSScript::Variable none;
                    none.Set(kNoSelection);
                    apVm->ReturnFromLatent(capture.stack.number, none);
                }
                return result;
            }
            }
        }
    }
    if (plan.suppress)
        return Empty(*stack);
    if (plan.open)
    {
        calls->Open(plan.cause, plan.task, plan.task == NativeTask::Training ? call.form : self);
        return Empty(*stack);
    }
    if (plan.task == NativeTask::FineCheck)
    {
        auto* faction = self ? Cast<TESFaction>(TESForm::GetById(self)) : nullptr;
        auto* player = PlayerCharacter::Get();
        if (view->host == view->local && view->balances && player && faction)
        {
            ENGINE_FUNCTION(bounty, 40641);
            stack->returnValue.Set(DirectTest::CanPay(*view, bounty(player, faction)));
            return BSScript::CallResult::kCompleted;
        }
    }
    if (plan.answer)
    {
        stack->returnValue.Set(*plan.answer);
        return BSScript::CallResult::kCompleted;
    }

    AwardPlan award;
    if (plan.rankPlayer)
    {
        if (plan.rankPlayer != kPlayer && !frame.Substitute(PlayerCharacter::Get(), apVm, plan.rankPlayer))
            return Empty(*stack);
        if (kind.award == Award::Relationship)
        {
            const auto* rank = frame.Argument(1);
            const auto* other = Cast<Actor>(TESForm::GetById(plan.rankOther));
            if (rank && rank->type == BSScript::Variable::kInteger && other && other->baseForm)
            {
                const auto source = SourceOf(*calls, top.pPrevious ? caller : 0, plan.rankPlayer);
                award = invocation.PlanAward(source, {Award::Relationship, other->baseForm->formID, rank->data.i});
            }
        }
    }
    else if (!kind.relationship && kind.award != Award::None && view->host == view->local)
    {
        auto source = SourceOf(*calls, top.pPrevious ? caller : 0, kind.method ? self : kPlayer);
        if (kind.award == Award::AdvanceSkill && top.pPrevious && top.pPrevious->pFunction)
        {
            auto& origin = *top.pPrevious->pFunction;
            source.script = Text(origin.GetObjectTypeName());
            source.function = Text(origin.GetName());
        }
        award = invocation.PlanAward(source, ReadAward(frame, kind.award));
        if (award.runNative && award.grant && kind.method && self != kPlayer &&
            !frame.Substitute(PlayerCharacter::Get(), apVm, self))
            return Empty(*stack);
    }
    auto& grant = award.grant;
    if (!award.runNative)
    {
        if (grant)
            calls->Granted(std::move(*grant));
        return Empty(*stack);
    }

    const auto* member = plan.remote && !grant ? calls->Character(*view, plan.cause) : nullptr;
    const auto* key = member && member->copy ? &*member->copy : nullptr;
#if COOP_TEST_HARNESS
    if (const auto observe = g_scriptObserver.load())
        observe(*view, plan, kind, self, *apFunction);
#endif
    // Only an immutable registration and its strong handle are usable here. Resolve() walks the frame's registry.
    const auto ref = key && member->handle ? Reference(member->handle, nullptr, key->form) : Reference{};
    auto* actor = key && ref.Get() && m_actors.Key(ref.Get()) == *key ? ref.Get() : nullptr;
    if (plan.remote && !grant)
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
            stack->returnValue.Set(Bribe(*npc, *actor));
            return BSScript::CallResult::kCompleted;
        }
        if (!frame.Substitute(actor, apVm))
            return Empty(*stack);
    }

    // Actor.PlaySubGraphAnimation is a void call. Copy the argument before the VM releases the frame.
    uint32_t graphTarget{};
    std::string subgraph;
    if (callback == 54734 && self)
    {
        const auto* name = frame.Argument(0);
        auto* target = self == kPlayer && plan.remote ? actor : Cast<Actor>(TESForm::GetById(self));
        if (target && name && name->type == BSScript::Variable::kString && name->data.s && *name->data.s &&
            std::string_view(name->data.s).size() <= kSubgraphLength)
        {
            graphTarget = target->GetHandle().handle.iBits;
            subgraph = name->data.s;
        }
    }
    const bool guestStat = kind.stat != StatKind::None && kind.stat == plan.cause.guestStat;
    const auto achievement = guestStat && kind.stat == StatKind::Achievement ? frame.Number(0) : 0;
    const Invocation native{calls.get(), plan.cause, stack->stackId, &plan, call.watch};
    const ScopedSet<const Invocation*> scope(s_active, &native);
    const auto result = apReal(apFunction, appStack, apLogger, apVm, aFlag);
    if (result == BSScript::CallResult::kCompleted || result == BSScript::CallResult::kInProgress)
    {
        if (plan.nextSeller)
            calls->RememberSeller(Key(stack), *plan.nextSeller);
        if (grant)
            calls->Granted(std::move(*grant));
        if (plan.task == NativeTask::Story)
            calls->Changed();
    }
    if (result == BSScript::CallResult::kCompleted)
    {
        if (achievement)
            spdlog::info("Guest VM completed Game.AddAchievement({})", achievement);
        if (kind.stat == StatKind::Increment && !guestStat)
            SignalProgress();
        if (graphTarget && input->ActiveScripts() == calls)
            input->PlayedSubgraph(graphTarget, std::move(subgraph), plan.cause);
        if (kind.timer.action != Registration::None)
            calls->Registered(handle, kind.timer, plan.cause);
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
    const auto* plan = s_active ? s_active->plan : nullptr;
    const bool move = job && job->pVtable && s_active && s_active->playerMove &&
                      static_cast<void**>(job->pVtable)[1] == reinterpret_cast<void*>(Engine::Function<56101>{}.Get());
    if (!job || !plan || (!move && plan->task != NativeTask::Cast && plan->task != NativeTask::Remove && !plan->items))
        return apReal(apVm, appJob);
    const auto calls = Active();
    if (!calls || s_active->calls != calls.get() || job->stackId != s_active->stack)
        return apReal(apVm, appJob);
    const auto key = Key(job);
    calls->Queue(key, DelayedScript{job->stackId, plan->cause, plan->debit, s_active->watch, plan->targetPlayer,
                                    plan->items, move});
    const bool queued = apReal(apVm, appJob);
    if (!queued)
        calls->Queue(key, {});
    return queued;
}

BSScript::Variable* Dispatch::Move(GuestScripts::DelayFunctor* apJob, BSScript::Variable* apResult,
                                   Engine::SignatureOf<56101>* apReal)
{
    const auto input = m_input();
    const auto calls = input ? input->scripts.load() : nullptr;
    const auto tag = calls && apJob ? calls->Run(Key(apJob), apJob->stackId) : std::nullopt;
    if (!tag || !tag->playerMove)
        return apReal(apJob, apResult);

    const auto view = calls->View();
    const auto part = SceneSource{tag->cause}.Part(*view, kPlayer, true);
    if (!input->CanAct() || part == PlayerPart::Ignore || part == PlayerPart::Original)
        return new (apResult) BSScript::Variable();
    const auto& job = *reinterpret_cast<const ScriptMoveFunctor*>(apJob);
    const Reference mover(job.mover);
    if (part == PlayerPart::Guest)
    {
        const auto* member = calls->Character(*view, tag->cause);
        if (!member || !member->copy || !mover.Get() || m_actors.Key(mover.Get()) != *member->copy)
            CountIgnored(IgnoredMove::Mover);
        else if (job.absolute)
            CountIgnored(IgnoredMove::Absolute);
        else if (auto dest = PlayerTravel(m_actors).Marker(job.marker))
        {
            dest->place.x += job.x;
            dest->place.y += job.y;
            dest->place.z += job.z;
            const auto& angles = mover.Get()->rotation;
            dest->place.yaw = (job.matchRotation ? dest->place.yaw : angles.z) + job.yaw;
            dest->place.pitch = (job.matchRotation ? dest->place.pitch : angles.x) + job.pitch;
            input->MoveGuest({view->world, member->player, member->body, *dest});
        }
        else
            CountIgnored(IgnoredMove::Marker);
        return new (apResult) BSScript::Variable();
    }

    auto* player = PlayerCharacter::Get();
    if (!player || mover.Get() != player)
        return new (apResult) BSScript::Variable();
    const auto before = QueuedTravel(*player);
    const Invocation moving{calls.get(), tag->cause};
    const ScopedSet<const Invocation*> scope(s_active, &moving);
    auto* result = apReal(apJob, apResult);
    if (player == PlayerCharacter::Get() && input->ActiveScripts() == calls)
    {
        const auto after = QueuedTravel(*player);
        if (after && after != before && !after->marker && !after->door &&
            (part == PlayerPart::Party || tag->cause.setup))
            input->ScriptMove(*after, part == PlayerPart::Party);
    }
    return result;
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
    if (!input->CanAct())
        return new (apResult) BSScript::Variable();
    const auto view = calls->View();
    Invocation casting{calls.get(), delayed->cause};
    const ScopedSet<const Invocation*> scope(s_active, &casting);
    if (!delayed->targetPlayer)
    {
        if (casting.cause.personal && !calls->Character(*view, casting.cause))
            return new (apResult) BSScript::Variable();
        return apReal(apJob, apResult);
    }
    auto& job = *reinterpret_cast<ScriptCastFunctor*>(apJob);
    const auto handle = CastTarget(*view, casting.cause, job.source);
    if (!handle)
        return new (apResult) BSScript::Variable();
    // 55744 has already dequeued this task. Only its explicitly player-directed target can change.
    const ScopedSet target(job.target, handle);
    return apReal(apJob, apResult);
}

namespace
{
ScriptItemRun ReadItemJob(const AddItemFunctor& aJob)
{
    return {ItemId{aJob.item}, aJob.count, {}, TESObjectREFR::FormIdByHandle(aJob.destination)};
}

ScriptItemRun ReadItemJob(const RemoveItemFunctor& aJob)
{
    return {ItemId{aJob.item}, aJob.count, TESObjectREFR::FormIdByHandle(aJob.source),
            TESObjectREFR::FormIdByHandle(aJob.destination)};
}

template <class Job>
BSScript::Variable* RunItem(const std::shared_ptr<ScriptGate>& aInput, Job* apJob, BSScript::Variable* apResult,
                            BSScript::Variable* (*apReal)(Job*, BSScript::Variable*))
{
    const auto calls = aInput ? aInput->scripts.load() : nullptr;
    if (!calls || !apJob)
        return apReal(apJob, apResult);
    const auto delayed = calls->Run(Key(apJob), apJob->job.stackId);
    if (!delayed)
        return apReal(apJob, apResult);
    if (!aInput->CanAct())
        return new (apResult) BSScript::Variable();
    const Invocation moving{calls.get(), delayed->cause};
    const ScopedSet<const Invocation*> scope(s_active, &moving);
    if (delayed->items)
        calls->CompleteItem(*delayed, ReadItemJob(*apJob));
    else if (delayed->debit)
        calls->Removed(delayed->cause, ItemId{apJob->item}, apJob->count, delayed->watch);
    else
        return apReal(apJob, apResult);
    // The return buffer is uninitialized. Skyrim still resumes its waiting stack once.
    return new (apResult) BSScript::Variable();
}
} // namespace

BSScript::Variable* Dispatch::Add(AddItemFunctor* apJob, BSScript::Variable* apResult,
                                  Engine::SignatureOf<56095>* apReal)
{
    return RunItem(m_input(), apJob, apResult, apReal);
}

BSScript::Variable* Dispatch::Remove(RemoveItemFunctor* apJob, BSScript::Variable* apResult,
                                     Engine::SignatureOf<56098>* apReal)
{
    return RunItem(m_input(), apJob, apResult, apReal);
}
} // namespace Coop::Native

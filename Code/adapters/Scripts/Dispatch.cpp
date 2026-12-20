#include <Forms/TESLevItem.h>
#include <Forms/TESQuest.h>
#include <Functions/Actor.h>
#include <Functions/Interface.h>
#include <Functions/Pairs.h>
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
#include <adapters/Quests/Story.h>
#include <adapters/Saves/FormState.h>
#include <adapters/Saves/Progress.h>
#include <adapters/Scenes/Capture.h>
#include <adapters/Scripts/Arguments.h>
#include <adapters/Scripts/Body.h>
#include <adapters/Scripts/CallScope.h>
#include <adapters/Scripts/Dispatch.h>
#include <adapters/Scripts/Filters.h>
#include <adapters/Scripts/Rewards.h>
#include <adapters/Travel/PlayerTravel.h>
#include <algorithm>
#include <array>
#include <bit>
#include <core/ProfileTypes.h>
#include <new>
#include <spdlog/spdlog.h>
#include <utility>
#include <vector>

namespace Coop::Native
{
using namespace Papyrus;
thread_local const Invocation* Papyrus::s_active;
thread_local const BSScript::StackFrame* Papyrus::s_soloCaller;

namespace
{
constexpr uint32_t kArguments = 16;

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
} // namespace

std::optional<Classification> Papyrus::Classify(BSScript::IFunction& aFunction, uintptr_t aImage, uintptr_t aEnd)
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
    const auto* local = view->Member(view->local);
    if (!local)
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
    return QueueReward(aReward, aQuiet, m_level, std::move(aCompleted));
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
    auto* vm = Papyrus::WaitingVm(aStack);
    if (!vm)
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

namespace
{
struct ActiveEvent
{
    std::shared_ptr<ScriptCallbacks> calls;
    Invocation event;
    const Invocation* previous{};
};
static_assert(sizeof(ActiveEvent) <= Dispatch::kEventBytes && alignof(ActiveEvent) <= alignof(void*));
} // namespace

Dispatch::EventAction Dispatch::BeforeEvent(uint64_t aHandle, const BSFixedString& aEvent, const void* apSender,
                                            void* apSlot)
{
    const auto calls = Active();
    if (!calls)
        return EventAction::Run;
    const auto plugin = ScriptEvent::Plugin(Key(apSender), m_image, m_imageEnd);
    const auto cause = calls->Event({aHandle, Text(aEvent), plugin}, Parent(*calls));
    if (!cause)
        return EventAction::Skip;
    auto* active = new (apSlot) ActiveEvent{calls, {calls.get(), *cause}, s_active};
    s_active = &active->event;
    return EventAction::Scoped;
}

void Dispatch::AfterEvent(void* apSlot)
{
    auto* active = std::launder(static_cast<ActiveEvent*>(apSlot));
    s_active = active->previous;
    active->~ActiveEvent();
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

std::optional<BSScript::Variable*> Dispatch::Move(GuestScripts::DelayFunctor* apJob, BSScript::Variable* apResult,
                                                  Engine::SignatureOf<56101>* apReal)
{
    const auto input = m_input();
    const auto calls = input ? input->scripts.load() : nullptr;
    const auto tag = calls && apJob ? calls->Run(Key(apJob), apJob->stackId) : std::nullopt;
    if (!tag || !tag->playerMove)
        return std::nullopt;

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

// As 56489 does before its add. A story's reward is rolled at the host's player's level.
void CompleteItems(ScriptCallbacks& aCalls, const DelayedScript& aDelayed, const AddItemFunctor& aJob)
{
    auto run = ReadItemJob(aJob);
    auto* list = TESForm::GetById(aJob.item);
    if (!list || list->formType != FormType::LeveledItem)
        return aCalls.CompleteItem(aDelayed, run);
    const bool story = aDelayed.items && aDelayed.items->operation == ScriptOp::Gift;
    const auto* receiver = story ? nullptr : Cast<TESObjectREFR>(TESForm::GetById(run.destination));
    if (!receiver)
        receiver = PlayerCharacter::Get();
    ENGINE_FUNCTION(level, 20205);
    ENGINE_FUNCTION(calculate, 14751);
    ENGINE_FUNCTION(release, 68175);
    TESLeveledList::Roll roll;
    calculate(static_cast<TESLevItem*>(list), level(receiver, false), static_cast<int16_t>(aJob.count), &roll, 0, true);
    for (uint32_t i = 0; i < roll.size; ++i)
    {
        const auto& given = roll.data[i];
        if (!given.form || given.count <= 0)
            continue;
        run.rolled = ItemId{given.form->formID};
        run.count = static_cast<uint32_t>(given.count);
        aCalls.CompleteItem(aDelayed, run);
    }
    if (roll.data)
        release(&roll);
}

void CompleteItems(ScriptCallbacks& aCalls, const DelayedScript& aDelayed, const RemoveItemFunctor& aJob)
{
    aCalls.CompleteItem(aDelayed, ReadItemJob(aJob));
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
        CompleteItems(*calls, *delayed, *apJob);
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

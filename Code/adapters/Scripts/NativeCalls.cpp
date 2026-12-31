#include <Forms/TESFaction.h>
#include <Forms/TESRace.h>
#include <Functions/Actor.h>
#include <Functions/References.h>
#include <Misc/GameVM.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <ScopedSet.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Saves/Progress.h>
#include <adapters/Scenes/Capture.h>
#include <adapters/Scripts/Arguments.h>
#include <adapters/Scripts/Body.h>
#include <adapters/Scripts/CallScope.h>
#include <adapters/Scripts/Dispatch.h>
#include <adapters/Scripts/Filters.h>
#include <adapters/Travel/PlayerTravel.h>
#include <algorithm>
#include <core/ReferenceTypes.h>
#if COOP_TEST_HARNESS
#include <adapters/Scripts/ScriptObserver.h>
#endif
#include <Values/WorldVisual.h>
#include <scripts/DirectTypes.h>
#include <spdlog/spdlog.h>
#include <utility>
#include <vector>

namespace Coop::Native
{
using namespace Papyrus;

BSScript::IVirtualMachine* Papyrus::WaitingVm(WaitingStack aStack)
{
    const auto* game = GameVM::Get();
    auto* vm = game ? game->virtualMachine : nullptr;
    return vm && Key(vm) == aStack.vm ? vm : nullptr;
}

bool Papyrus::BeginWait(WaitingStack aStack)
{
    auto* vm = WaitingVm(aStack);
    if (!vm || !aStack.number || !aStack.instance)
        return false;
    // NativeFunctionBase::Call (104651) uses the same 104851 wait before running a latent native.
    reinterpret_cast<BSScript::VirtualMachine*>(vm)->WaitOnLatent(aStack.number);
    return true;
}

namespace
{
constexpr uint32_t kEquipItem = 54661;
constexpr uint32_t kPlayIdle = 54732;
constexpr uint32_t kPlaySubGraphAnimation = 54734;
constexpr uint32_t kShowMessage = 55255;
constexpr uint32_t kSendAnimationEvent = 55380;
constexpr uint32_t kRemoveCrossFade = 55949;
constexpr uint32_t kMoveTo = 56199;
constexpr uint32_t kPlaceAtMe = 56203;
constexpr uint32_t kPlaceActorAtMe = 56204;

// Own the displaced script values until the native has copied them. No process-wide player switch.
class BorrowedArguments : public ScriptArguments
{
  public:
    using ScriptArguments::ScriptArguments;
    NO_COPY_MOVE(BorrowedArguments);
    ~BorrowedArguments()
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
    bool Substitute(Actor* apActor, BSScript::IVirtualMachine* apVm, uint32_t aFrom = kPlayerRef,
                    bool aSelfOnly = false)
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

StoryReward ReadAward(BorrowedArguments& aArgs, Award aKind)
{
    using enum Award;
    using Value = BSScript::Variable;
    const auto* first = aArgs.Argument(0);
    const auto* second = aArgs.Argument(1);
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

// These are the arguments supplied to NativeFunctionBase::Call (104651), including the VM's stack slot.
struct OriginalCall
{
    BSScript::IFunction* function;
    BSScript::Stack** slot;
    void* logger;
    BSScript::IVirtualMachine* vm;
    bool flag;
    Engine::SignatureOf<104651>* run;

    BSScript::CallResult operator()() const
    {
        return run(function, slot, logger, vm, flag);
    }
};

using Result = BSScript::CallResult;
using Handled = std::optional<Result>;
} // namespace

// Lives for one synchronous call. Keep the view and displaced VM values pinned until the original returns.
struct Dispatch::PapyrusCall
{
    Dispatch& dispatch;
    const std::shared_ptr<ScriptGate>& input;
    const std::shared_ptr<ScriptCallbacks>& calls;
    const OriginalCall& original;
    BSScript::Stack& stack;
    const NativeKind& kind;
    uint32_t callback;

    const WaitingStack waiting = IdentifyStack(stack, original.vm);
    BSScript::StackFrame& top = *stack.pTop;
    BorrowedArguments args{top, original.function->GetParamCount()};
    const uint64_t handle = HandleOf(&top.self);
    const uint32_t self = BSScript::IsFormHandle(handle) ? BSScript::FormIdOfHandle(handle) : 0;
    const uint64_t caller = top.pPrevious ? HandleOf(&top.pPrevious->self) : handle;
    const ScriptInvocation invocation = calls->Native(Key(&stack), caller);
    const ScriptView& view = *invocation.view;
    // Observe reads the stack and the pinned invocation above. Plan uses only its value result.
    const NativeCall call = Observe();
    const NativePlan plan = Plan();

    [[nodiscard]] NativePlan Plan() const
    {
        if (call.kind.task != NativeTask::Gift || invocation.cause.line.player != PlayerId{} || view.local != view.host)
            return invocation.Plan(call);
        const auto* provider = self ? Cast<Actor>(TESForm::GetById(self)) : nullptr;
        const auto source = provider ? provider->GetHandle().handle.iBits : 0;
        return invocation.Plan(call, dispatch.PlayerRanges(view, source));
    }

    Result Run();
    NativeCall Observe();
    void ReadItem(NativeCall& aCall);
    Result Gift();
    Result Stat();
    Result Suppress();
    void RecordPersonalCall() const;
    Handled ChangeRace();
    Result Place();
    Handled MoveCopy();
    Handled StagePlayer();
    Result MovePlayer(PlayerPart aPart, uint32_t aTarget);
    Handled Screen();
    Handled ReplyHere();
    AwardPlan PrepareAward();
    Result RunWithAward(AwardPlan aAward);
    Handled AddressGuest(Actor* apActor);
    Result CallOriginal(Actor* apActor, std::optional<ScriptGrant>& aGrant);
};

BSScript::CallResult Dispatch::Call(BSScript::IFunction* apFunction, BSScript::Stack** appStack, void* apLogger,
                                    BSScript::IVirtualMachine* apVm, bool aFlag, Engine::SignatureOf<104651>* apReal)
{
    const OriginalCall original{apFunction, appStack, apLogger, apVm, aFlag, apReal};
    const auto input = m_input();
    const auto calls = input ? input->ActiveScripts() : nullptr;
    auto* stack = appStack ? *appStack : nullptr;
    if (!input && stack && stack->pTop)
    {
        // Solo has no routing view. Borrow only for the synchronous native, never through a VM wait.
        const ScopedSet<const BSScript::StackFrame*> caller(s_soloCaller, stack->pTop->pPrevious);
        return original();
    }
    if (!input || !stack || !stack->pTop || !apFunction || !apVm)
        return original();

    const auto nativeKind = Classify(*apFunction, m_image, m_imageEnd);
    if (!nativeKind)
        return original();
    const auto& [kind, callback] = *nativeKind;
    if (!calls)
    {
        // A native picker opened during admission could outlive it and pay its own unchecked total.
        if (kind.task != NativeTask::Gift)
            return original();
        stack->returnValue.Set(int32_t{});
        return Result::kCompleted;
    }
    PapyrusCall native{*this, input, calls, original, *stack, kind, callback};
    const auto result = native.Run();
    if (native.plan.nextSeller && (result == Result::kCompleted || result == Result::kInProgress))
        calls->RememberSeller(Key(stack), *native.plan.nextSeller);
    return result;
}

Result Dispatch::PapyrusCall::Run()
{
    if (plan.task == NativeTask::Gift)
        return Gift();
    if ((plan.remote || plan.suppress) && kind.stat != StatKind::None)
        return Stat();
    if (plan.weather)
        input->CastWeather(*plan.weather);
    // A new guest query can still show a local box or a formatted HUD notice. A lost body cannot.
    if (plan.suppress && (plan.cause.personal || !ScreenCapture::IsMessage(callback)))
        return Suppress();

    if (plan.itemPlayer && !args.Substitute(PlayerCharacter::Get(), original.vm, plan.itemPlayer, true))
        return Empty(stack);
    RecordPersonalCall();
    if (kind.race)
        if (const auto result = ChangeRace())
            return *result;
    if (kind.disable && plan.cause.personal && view.local != view.host && input->CanAct() &&
        calls->DisablePlaced(waiting, self))
        return Empty(stack);
    if ((callback == kPlaceAtMe || callback == kPlaceActorAtMe) && view.local != view.host && self == kPlayerRef)
        return Place();
    if (callback == kMoveTo && self != kPlayerRef)
        if (const auto result = MoveCopy())
            return *result;
    if (plan.task == NativeTask::Dress && plan.items)
    {
        if (input->ActiveScripts() == calls)
            calls->Dress(plan);
        return Empty(stack);
    }
    if (callback == kPlayIdle || callback == kSendAnimationEvent || callback == kMoveTo)
        if (const auto result = StagePlayer())
            return *result;
    if (const auto result = ReplyHere())
        return *result;
    return RunWithAward(PrepareAward());
}

NativeCall Dispatch::PapyrusCall::Observe()
{
    NativeCall observed{kind, self};
    if (kind.task == NativeTask::Inventory)
    {
        const auto* receiver = self ? Cast<Actor>(TESForm::GetById(self)) : nullptr;
        observed.teammate = receiver && (receiver->flags1 & Actor::kPlayerTeammate) != 0;
        observed.forceInventory = args.Flag(0);
    }
    if (kind.task == NativeTask::Story && self)
        observed.bodyQuest = calls->BodyQuest(self);
    if (kind.weather && *kind.weather != WeatherAction::Release)
    {
        observed.overrideWeather = args.Flag(0);
        observed.accelerate = *kind.weather == WeatherAction::Set && args.Flag(1);
    }
    if (kind.target)
        observed.target = Form(args.Argument(kind.target));
    const bool items = kind.task == NativeTask::Remove || kind.task == NativeTask::Add ||
                       (kind.task == NativeTask::Count && !kind.gold);
    if (items || kind.task == NativeTask::Training || kind.relationship)
        observed.form = args.FirstForm();
    if (items && observed.form)
        ReadItem(observed);
    // 54661 adds missing clothes directly through 16053. There is no delayed AddItem job to observe.
    if (callback == kEquipItem && top.pPrevious)
    {
        const auto form = args.FirstForm();
        const auto* armor = IsFileForm(form) ? TESForm::GetById(form) : nullptr;
        if (armor && armor->formType == FormType::Armor)
        {
            observed.kind.task = NativeTask::Dress;
            observed.form = form;
            observed.preventRemoval = args.Flag(1);
        }
    }
    if ((observed.kind.task == NativeTask::Add || observed.kind.task == NativeTask::Dress) && top.pPrevious)
        observed.origin = SourceOf(*calls, caller, self);
    return observed;
}

void Dispatch::PapyrusCall::ReadItem(NativeCall& aCall)
{
    if (kind.task == NativeTask::Remove)
    {
        const auto to = HandleOf(args.Argument(3));
        // A supplied but invalid target must never turn a transfer into a party price.
        if (to)
            aCall.destination =
                BSScript::IsFormHandle(to) && BSScript::FormIdOfHandle(to) ? BSScript::FormIdOfHandle(to) : UINT32_MAX;
    }
    auto* item = TESForm::GetById(aCall.form);
    // 56489 rolls a leveled list only when the queued AddItem runs.
    if (kind.task == NativeTask::Add && item && item->formType == FormType::LeveledItem)
        return;
    if (!ItemBase(item))
        aCall.form = 0; // A specific reference or a form list has its own native semantics.
    else if (caller && !(caller >> 48) && !aCall.destination && kind.task != NativeTask::Add &&
             item->formID != static_cast<uint32_t>(kGold))
    {
        auto quest = BSScript::FormIdOfHandle(caller);
        if (invocation.cause.line.info == quest)
            quest = invocation.cause.line.quest;
        aCall.watch = PlayerFilter(quest, item);
    }
}

Result Dispatch::PapyrusCall::Gift()
{
    const auto* list = args.Argument(1);
    const GiftOffer offer{
        .filter = Form(list), .giving = args.Flag(0), .showStolen = args.Flag(2), .useFavorPoints = args.Flag(3)};
    if (plan.suppress || input->ActiveScripts() != calls || !list || (!offer.filter && list->GetObject()) ||
        !BeginWait(waiting))
    {
        stack.returnValue.Set(int32_t{});
        return Result::kCompleted;
    }
    if (calls->WaitForGift(waiting, plan.cause, self, offer) == ScriptPost::Refused)
        dispatch.ReturnNumber(waiting, 0);
    return Result::kInProgress;
}

Result Dispatch::PapyrusCall::Stat()
{
    const bool query = kind.stat == StatKind::Query;
    const auto fallback = [&] {
        if (!query)
            return Empty(stack);
        stack.returnValue.Set(int32_t{});
        return Result::kCompleted;
    };
    if (plan.suppress || input->ActiveScripts() != calls)
        return fallback();
    PlayerStat request{kind.stat};
    if (kind.stat != StatKind::Achievement)
        request.name = args.Text();
    if (!query)
    {
        const auto* amount = args.Argument(kind.stat == StatKind::Increment ? 1U : 0U);
        if (!amount || amount->type != BSScript::Variable::kInteger)
            return fallback();
        request.amount = amount->data.i;
    }
    if (!BeginWait(waiting))
        return fallback();
    if (calls->WaitForStat(waiting, plan.cause, std::move(request)) == ScriptPost::Refused)
        dispatch.ReturnNumber(waiting, query ? std::optional<int32_t>{0} : std::nullopt);
    return Result::kInProgress;
}

Result Dispatch::PapyrusCall::Suppress()
{
    // Quest.SetStage is a script wrapper around SetCurrentStageID.
    if (plan.task == NativeTask::Story && kind.stage && invocation.cause.personal && !call.bodyQuest && input->CanAct())
    {
        auto* source = top.pPrevious;
        if (source && Form(&source->self) == self)
            source = source->pPrevious;
        const auto* index = args.Argument(0);
        if (source && index && index->type == BSScript::Variable::kInteger)
            calls->RequestStage(invocation.cause, Form(&source->self), self, args.Number(0));
    }
    return Empty(stack);
}

void Dispatch::PapyrusCall::RecordPersonalCall() const
{
    // Observe dispatch, including methods with their own relay. The worker can prove NPC registration
    // from the published copy list. Neither a temporary form ID nor an argument implies host ownership.
    if (self && self != kPlayerRef && view.local != view.host && plan.cause.personal && !plan.remote &&
        plan.cause.line.player == view.local && input->CanAct())
    {
        const auto copy = dispatch.m_actors.GuestCopy(self, true);
        if (copy && copy->world == view.world && copy->registration)
            CountPersonalNpcCall(Text(original.function->GetObjectTypeName()), Text(original.function->GetName()));
    }
}

Handled Dispatch::PapyrusCall::ChangeRace()
{
    if (self == kPlayerRef && plan.cause.personal && top.pPrevious && calls->BodyQuest(caller))
    {
        auto* owner = top.pPrevious->self.GetObject();
        auto* player = PlayerCharacter::Get();
        auto* target = args.Argument(0);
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
                auto* restored = TESForm::GetById(race);
                if (!restored || restored->formType != FormType::Race || restored->IsDeleted())
                    return Empty(stack);
                target->SetForm(restored, original.vm);
                if (!target->GetObject())
                    return Empty(stack);
            }
        }
    }
    return {};
}

Result Dispatch::PapyrusCall::Place()
{
    ScriptPlacement what{args.FirstForm()};
    if (callback == kPlaceActorAtMe)
    {
        if (HandleOf(args.Argument(2)))
            return Empty(stack); // A supplied encounter zone cannot be treated as the default zone.
        what.actor = true;
        what.level = args.Number(1);
    }
    else
    {
        what.count = args.Number(1);
        what.persistent = args.Flag(2);
        what.disabled = args.Flag(3);
    }
    const auto request = invocation.Place(self, what);
    if (!request || !input->CanAct() || input->ActiveScripts() != calls)
        return Empty(stack);
    if (!BeginWait(waiting))
        return Empty(stack);
    // Shutdown can win between the VM wait and the post. A replaced VM owns no such return.
    if (calls->WaitForPlacement(waiting, *request) == ScriptPost::Refused)
        original.vm->ReturnToStack(waiting.number, waiting.instance, BSScript::Variable{});
    return Result::kInProgress;
}

Handled Dispatch::PapyrusCall::MoveCopy()
{
    // 56199 normally queues a post-render MoveToFunctor. Only intercept a registered guest NPC copy.
    // Player movement (including a story trip) retains its separate travel path.
    if (const auto copy = dispatch.m_actors.GuestCopy(self, true))
    {
        const auto marker = args.FirstForm();
        const auto move = invocation.MoveCopy(*copy, marker, {args.Scalar(1), args.Scalar(2), args.Scalar(3)},
                                              args.Flag(4), dispatch.m_actors.GuestCopy(marker, false));
        if (move && input->CanAct())
            input->MoveNpc(*move);
        else
            CountIgnored(IgnoredMove::Marker);
        return Empty(stack);
    }
    return {};
}

Handled Dispatch::PapyrusCall::StagePlayer()
{
    const uint32_t target = callback == kSendAnimationEvent ? args.FirstForm() : self;
    const auto part = SceneSource{plan.cause}.Part(view, target, callback == kMoveTo);
    if (part == PlayerPart::Ignore)
        return Empty(stack);
    if (part == PlayerPart::Original)
        return {};
    const auto screens = input->screens.load();
    if (!input->CanAct() || (callback != kMoveTo && !screens))
        return Empty(stack);
    Invocation native{calls.get(), plan.cause, stack.stackId, &plan};
    native.playerMove = callback == kMoveTo;
    const ScopedSet<const Invocation*> scope(s_active, &native);
    const SceneSource source{plan.cause, caller};
    if (native.playerMove)
        return MovePlayer(part, target);

    ScreenEffect effect = callback == kPlayIdle ? ScreenEffect{.op = ScreenOp::Idle, .form = args.FirstForm()}
                                                : ScreenEffect{.op = ScreenOp::Animation, .text = args.Text(1)};
    if (part == PlayerPart::Guest)
    {
        // A synchronous VM call can observe admission here, before the guest performs the idle.
        const bool accepted = screens->Post(source, std::move(effect));
        if (callback == kPlayIdle)
        {
            stack.returnValue.Set(accepted);
            return Result::kCompleted;
        }
        return Empty(stack);
    }
    if (target != kPlayerRef && !args.Substitute(PlayerCharacter::Get(), original.vm, target))
        return Empty(stack);
    const auto result = original();
    if (part == PlayerPart::Party && result == Result::kCompleted && input->CanAct() &&
        (callback != kPlayIdle || (stack.returnValue.type == BSScript::Variable::kBoolean && stack.returnValue.data.b)))
        screens->Post(source, std::move(effect));
    return result;
}

Result Dispatch::PapyrusCall::MovePlayer(PlayerPart aPart, uint32_t aTarget)
{
    // 56199 creates the job. Its target marker must not change with the mover.
    if (aPart == PlayerPart::Guest)
    {
        const auto* member = calls->Character(view, plan.cause);
        if (!member || !member->copy || !member->handle)
            return Empty(stack);
        const Reference mover(member->handle, nullptr, member->copy->form);
        if (!mover.Get() || dispatch.m_actors.Key(mover.Get()) != *member->copy ||
            !args.Substitute(mover.Get(), original.vm, aTarget, true))
            return Empty(stack);
        return original(); // Keep the guest registration's strong handle through job construction.
    }
    if (aTarget != kPlayerRef && !args.Substitute(PlayerCharacter::Get(), original.vm, aTarget, true))
        return Empty(stack);
    return original();
}

Handled Dispatch::PapyrusCall::ReplyHere()
{
    if (ScriptQuestion::Recognizes(plan.task))
    {
        const auto answer = dispatch.Question(*calls, view, plan, self, Form(args.Argument(0)), stack, original.vm);
        if (answer)
            return *answer;
    }
    // The screen callbacks fall within this range on 1.7.104. Capture checks the exact id.
    if (callback >= kShowMessage && callback <= kRemoveCrossFade)
        if (const auto result = Screen())
            return *result;
    if (plan.suppress)
        return Empty(stack);
    if (plan.open)
    {
        calls->Open(plan.cause, plan.task, plan.task == NativeTask::Training ? call.form : self);
        return Empty(stack);
    }
    if (plan.task == NativeTask::FineCheck)
    {
        auto* faction = self ? Cast<TESFaction>(TESForm::GetById(self)) : nullptr;
        auto* player = PlayerCharacter::Get();
        if (view.host == view.local && view.balances && player && faction)
        {
            ENGINE_FUNCTION(bounty, 40641);
            stack.returnValue.Set(DirectTest::CanPay(view, bounty(player, faction)));
            return Result::kCompleted;
        }
    }
    if (plan.answer)
    {
        stack.returnValue.Set(*plan.answer);
        return Result::kCompleted;
    }
    return {};
}

Handled Dispatch::PapyrusCall::Screen()
{
    const auto screens = input->screens.load();
    if (!screens || input->ActiveScripts() != calls)
        return {};
    ScreenCapture capture{*input, *screens, {plan.cause, caller, !top.pPrevious}, waiting};
    switch (capture.Read(callback, view, args, self))
    {
    case ScreenPath::Original:
        if (ScreenCapture::IsMessage(callback))
            return original();
        break;
    case ScreenPath::Posted:
        return Empty(stack);
    case ScreenPath::Format: {
        const Invocation native{calls.get(), plan.cause, stack.stackId, &plan, {}, &capture};
        const ScopedSet<const Invocation*> scope(s_active, &native);
        const auto result = original();
        if (capture.refused && input->scripts.load() == calls)
            dispatch.ReturnNumber(waiting, kNoSelection);
        return result;
    }
    }
    return {};
}

AwardPlan Dispatch::PapyrusCall::PrepareAward()
{
    AwardPlan award;
    if (plan.rankPlayer)
    {
        if (plan.rankPlayer != kPlayerRef && !args.Substitute(PlayerCharacter::Get(), original.vm, plan.rankPlayer))
            return {.runNative = false};
        if (kind.award == Award::Relationship)
        {
            const auto* rank = args.Argument(1);
            const auto* other = Cast<Actor>(TESForm::GetById(plan.rankOther));
            if (rank && rank->type == BSScript::Variable::kInteger && other && other->baseForm)
            {
                const auto source = SourceOf(*calls, top.pPrevious ? caller : 0, plan.rankPlayer);
                award = invocation.PlanAward(source, {Award::Relationship, other->baseForm->formID, rank->data.i});
            }
        }
    }
    else if (!kind.relationship && kind.award != Award::None && view.host == view.local)
    {
        auto source = SourceOf(*calls, top.pPrevious ? caller : 0, kind.method ? self : kPlayerRef);
        if (kind.award == Award::AdvanceSkill && top.pPrevious && top.pPrevious->pFunction)
        {
            auto& origin = *top.pPrevious->pFunction;
            source.script = Text(origin.GetObjectTypeName());
            source.function = Text(origin.GetName());
        }
        award = invocation.PlanAward(source, ReadAward(args, kind.award));
        if (award.runNative && award.grant && kind.method && self != kPlayerRef &&
            !args.Substitute(PlayerCharacter::Get(), original.vm, self))
            return {.runNative = false};
    }
    return award;
}

Result Dispatch::PapyrusCall::RunWithAward(AwardPlan aAward)
{
    auto& grant = aAward.grant;
    if (!aAward.runNative)
    {
        if (grant)
            calls->Granted(std::move(*grant));
        return Empty(stack);
    }

    const auto* member = plan.remote && !grant ? calls->Character(view, plan.cause) : nullptr;
    const auto* key = member && member->copy ? &*member->copy : nullptr;
#if COOP_TEST_HARNESS
    if (const auto observe = g_scriptObserver.load())
        observe(view, plan, kind, self, *original.function);
#endif
    // Only an immutable registration and its strong handle are usable here. Resolve() walks the frame's registry.
    const auto ref = key && member->handle ? Reference(member->handle, nullptr, key->form) : Reference{};
    auto* actor = key && ref.Get() && dispatch.m_actors.Key(ref.Get()) == *key ? ref.Get() : nullptr;
    if (plan.remote && !grant)
        if (const auto result = AddressGuest(actor))
            return *result;
    return CallOriginal(actor, grant);
}

Handled Dispatch::PapyrusCall::AddressGuest(Actor* apActor)
{
    if (plan.task == NativeTask::Player)
    {
        if (!apActor)
            return Empty(stack);
        stack.returnValue.SetActor(apActor, original.vm);
        return Result::kCompleted;
    }
    if (plan.task == NativeTask::Bribe)
    {
        auto* npc = self ? Cast<Actor>(TESForm::GetById(self)) : nullptr;
        if (!apActor || !npc)
            return Empty(stack);
        stack.returnValue.Set(dispatch.Bribe(*npc, *apActor));
        return Result::kCompleted;
    }
    if (!args.Substitute(apActor, original.vm))
        return Empty(stack);
    return {};
}

Result Dispatch::PapyrusCall::CallOriginal(Actor* apActor, std::optional<ScriptGrant>& aGrant)
{
    // Actor.PlaySubGraphAnimation is a void call. Copy its argument before the VM releases the frame.
    uint32_t graphTarget{};
    std::string subgraph;
    if (callback == kPlaySubGraphAnimation && self)
    {
        const auto* name = args.Argument(0);
        auto* target = self == kPlayerRef && plan.remote ? apActor : Cast<Actor>(TESForm::GetById(self));
        if (target && name && name->type == BSScript::Variable::kString && name->data.s && *name->data.s &&
            std::string_view(name->data.s).size() <= kSubgraphLength)
        {
            graphTarget = target->GetHandle().handle.iBits;
            subgraph = name->data.s;
        }
    }
    const bool guestStat = kind.stat != StatKind::None && kind.stat == plan.cause.guestStat;
    const auto achievement = guestStat && kind.stat == StatKind::Achievement ? args.Number(0) : 0;
    const Invocation native{calls.get(), plan.cause, stack.stackId, &plan, call.watch};
    const ScopedSet<const Invocation*> scope(s_active, &native);
    const auto result = original();
    if (result == Result::kCompleted || result == Result::kInProgress)
    {
        if (aGrant)
            calls->Granted(std::move(*aGrant));
        if (plan.task == NativeTask::Story)
            calls->Changed();
    }
    if (result == Result::kCompleted)
    {
        if (achievement)
            spdlog::info("Guest VM completed Game.AddAchievement({})", achievement);
        if (kind.stat == StatKind::Increment && !guestStat)
            SignalProgress();
        if (graphTarget && input->ActiveScripts() == calls)
            input->PlayedSubgraph(graphTarget, std::move(subgraph), plan.cause);
        if (kind.timer.action != Registration::None)
            calls->Registered(handle, kind.timer, plan.cause);
        if (plan.remote && plan.task == NativeTask::Alias && Form(&stack.returnValue) == kPlayerRef)
        {
            if (!apActor)
                return Empty(stack);
            stack.returnValue.SetActor(apActor, original.vm);
        }
    }
    return result;
}
} // namespace Coop::Native

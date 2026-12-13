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
#include <core/ProfileTypes.h>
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

namespace
{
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
} // namespace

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
            case ScreenPath::Format: {
                const Invocation native{calls.get(), plan.cause, stack->stackId, &plan, {}, &capture};
                const ScopedSet<const Invocation*> scope(s_active, &native);
                const auto result = apReal(apFunction, appStack, apLogger, apVm, aFlag);
                if (capture.refused && input->scripts.load() == calls && apVm->IsWaitingOnLatent(capture.stack.number))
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
} // namespace Coop::Native

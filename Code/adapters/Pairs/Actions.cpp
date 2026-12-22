#include <AI/AIProcess.h>
#include <Animation/ActorMediator.h>
#include <Animation/TESActionData.h>
#include <Camera/PlayerCamera.h>
#include <Forms/BGSAction.h>
#include <Forms/TESIdleForm.h>
#include <Forms/TESObjectCELL.h>
#include <Misc/MiddleProcess.h>
#include <ScopedSet.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Pairs/Pairs.h>
#include <copy/CopyTypes.h>
#include <cstring>
#if COOP_TEST_HARNESS
#include <adapters/Pairs/ActionObserver.h>
#endif

namespace Coop::Native
{
namespace
{
struct Selection
{
    TESActionData* data{};
    ActorKey actor;
    std::shared_ptr<PairCallbacks> input;
    uint32_t random{};
    uint32_t type{};
    bool deferred{};
};

struct Grant
{
    TESActionData& data;
    const PairAction& action;
    const PairSweep& sweep;
    std::shared_ptr<PairCallbacks> input;
    const void* scene{};
    InstanceId id{};
};

thread_local Selection* s_selection{};
thread_local Grant* s_grant{};
thread_local Grant* s_start{};
thread_local Grant* s_layout{};
} // namespace

uint8_t Pairs::Action(ActorMediator* apMediator, TESActionData* apData, Engine::SignatureOf<38949>* apReal)
{
    Selection selection;
    // 32803 performs the target's half through 41557 -> 38949 inside the grant.
    if (!s_grant && apData && !(apData->someFlag & (BGSActionData::kTransitionNoAnimation | BGSActionData::kSkip)))
    {
        Actor* actor = *apData->actor;
        if (const auto row = Identify(actor))
        {
            if (apData->action && RefusesOwnAction(row->binding.copy, apData->action->formID))
                return 0;
            selection = {apData, row->binding.key, row->input, actor->GetGraphRandom(),
                         apData->unkInput | (apData->someFlag ? 4U : 0U)};
        }
    }
    const ScopedSet scope(s_selection, &selection);
    const auto result = apReal(apMediator, apData);
#if COOP_TEST_HARNESS
    if (const auto observe = g_actionObserver.load(); observe && result && !selection.deferred && apData)
        observe(*apData);
#endif
    return selection.deferred ? 0 : result;
}

int Pairs::Start(void* apManager, TESActionData* apData, Engine::SignatureOf<32803>* apReal)
{
    const ScopedSet scope(s_start, s_grant && &s_grant->data == apData ? s_grant : nullptr);
    auto* pick = s_selection;
    if (!s_start && pick && pick->data == apData && pick->deferred)
        return 0;
    if (!s_start && apData && pick && pick->data == apData && apData->action &&
        apData->idleForm && apData->target && apData->target->formType == Actor::Type)
    {
        const auto* lead = apData->eventName.AsAscii();
        const auto* partner = apData->targetEventName.AsAscii();
        const auto attacker = Identify(*apData->actor);
        const auto victim = Identify(static_cast<Actor*>(*apData->target));
        if (lead && *lead && partner && *partner && attacker && attacker->binding.key == pick->actor &&
            attacker->input == pick->input)
        {
            // A target without a current registration can only fall back to the ordinary swing.
            const ActorKey target = victim && victim->input == pick->input ? victim->binding.key : ActorKey{};
            Attack attack{pick->actor.body, target.body, 0,
                          {pick->type, apData->action->formID, apData->idleForm->formID, pick->random, lead, partner}};
            Swing previous;
            {
                std::lock_guard guard(m_lock);
                const auto it = m_actors.find(attack.attacker.actor);
                if (!m_detached && it != m_actors.end() && it->second.binding.key == pick->actor &&
                    it->second.input == pick->input)
                {
                    attack.swing = ++m_nextSwing;
                    previous = it->second.swing;
                    it->second.swing = {attack.swing, target};
                }
            }
            const SelectedSwing swing{attack, {pick->actor, target}, attacker->binding.player, attacker->binding.copy};
            const bool deferred = attack.swing && pick->input->Select(swing, PairSource::Selection, m_canAct());
            spdlog::debug("Kill move pick {} by {:X} on {:X} (idle {:X}): {}, {}", lead, apData->actor->formID,
                          (*apData->target)->formID, apData->idleForm->formID,
                          deferred ? "deferred" : "passed to Skyrim",
                          attack.swing ? Describe(pick->input->Refusal(swing)) : "the attacker has no swing row");
            if (deferred)
            {
                pick->deferred = true;
                return 0;
            }
            std::lock_guard guard(m_lock);
            const auto it = m_actors.find(attack.attacker.actor);
            if (attack.swing && it != m_actors.end() && it->second.swing.id == attack.swing)
                it->second.swing = previous;
        }
        else
            spdlog::debug("Kill move pick {} by {:X} on {:X} (idle {:X}): passed to Skyrim, {}", lead ? lead : "",
                          apData->actor->formID, (*apData->target)->formID, apData->idleForm->formID,
                          !lead || !*lead || !partner || !*partner ? "no paired event names"
                                                                     : "the attacker is not this pick's");
    }
    else if (!s_start && apData && pick && pick->data == apData)
        spdlog::debug("Kill move pick by {:X}: passed to Skyrim, no action, idle or actor target",
                      apData->actor ? apData->actor->formID : 0);
    return apReal(apManager, apData);
}

bool Pairs::WindUp(const Attack& aAttack)
{
    // The refusal at 32803 already made 42350 retry without a target on the input frame.
    // Admit that swing only. A late serial callback must never reopen it or start a second one.
    std::lock_guard guard(m_lock);
    const auto it = m_actors.find(aAttack.attacker.actor);
    if (m_detached || it == m_actors.end() || it->second.binding.key.body != aAttack.attacker)
        return false;
    auto& swing = it->second.swing;
    const auto target = m_actors.find(aAttack.victim.actor);
    if (swing.id != aAttack.swing || swing.hit || swing.admitted || swing.target.body != aAttack.victim ||
        target == m_actors.end() || target->second.binding.key != swing.target)
        return false;
    swing.admitted = true;
    return true;
}

std::optional<SwingState> Pairs::ReadSwing(const Attack& aAttack) const
{
    const auto row = Read(aAttack.attacker);
    if (!row || row->swing.id != aAttack.swing || row->swing.hit || !row->swing.admitted)
        return {};
    const Reference ref(row->binding.handle, row->identity, row->binding.key.form);
    const auto* actor = ref.Get();
    if (!actor)
        return {};
    const auto& state = actor->actorState;
    return SwingState{state.GetAttackState(), state.IsRecoiling(), actor->IsDead(), row->binding.player};
}

void Pairs::Hit(Actor* apActor)
{
    const auto row = Identify(apActor);
    if (!row || !row->swing.id || row->swing.hit)
        return;
    const auto& key = row->binding.key;
    {
        std::lock_guard guard(m_lock);
        const auto it = m_actors.find(key.body.actor);
        if (it == m_actors.end() || it->second.binding.key != key ||
            it->second.swing.id != row->swing.id || it->second.swing.hit)
            return;
        it->second.swing.hit = true;
    }
    row->input->Hit(key.body, row->swing.id);
}

bool Pairs::PerformGrantedPair(const PairAction& aAction, const PairSweep& aSweep)
{
    const auto lead = Read(aAction.actors.attacker);
    const auto partner = Read(aAction.actors.victim);
    if (!lead || !partner || lead->identity == partner->identity || lead->input != partner->input ||
        aAction.instance == InstanceId{})
        return false;
    const Reference first(lead->binding.handle, lead->identity, aAction.actors.attacker.form);
    const Reference second(partner->binding.handle, partner->identity, aAction.actors.victim.form);
    auto* actor = first.Get();
    auto* target = second.Get();
    const auto available = [&](const Entry& row, Actor* p) {
        return Current(row, p) && !p->IsDead() && !p->actorState.IsKnockedDown() && !p->IsInRagdollState() &&
               !p->InPair() && !p->IsInKillMove();
    };
    if (!available(*lead, actor) || !available(*partner, target) || !lead->input->Eligible(Facts(*lead, *actor)) ||
        !partner->input->Eligible(Facts(*partner, *target)) || !Ready(*lead, *actor, aAction.lead) ||
        !Ready(*partner, *target, aAction.partner))
        return false;

    auto* action = Cast<BGSAction>(TESForm::GetById(aAction.action));
    auto* idle = Cast<TESIdleForm>(TESForm::GetById(aAction.idle));
    auto* mediator = ActorMediator::Get();
    if (!action || action->IsDeleted() || !idle || idle->IsDeleted() || !mediator)
        return false;
    const auto remember = [&](const Entry& row, Actor& body) {
        const auto* middle = body.currentProcess ? body.currentProcess->middleProcess : nullptr;
        const auto assigned = &body == target ? lead->binding.handle : *TESObjectREFR::GetNullHandle();
        Recovery saved{body.killerHandle, assigned, middle && middle->deferredKill != 0};
        if (&body == PlayerCharacter::Get())
            if (const auto* camera = PlayerCamera::Get(); camera && camera->state)
            {
                saved.camera = camera->state->id == TESCameraState::kFirstPerson;
                saved.target = camera->cameraTarget;
            }
        std::lock_guard guard(m_lock);
        const auto it = m_actors.find(row.binding.key.body.actor);
        if (m_detached || it == m_actors.end() || it->second.binding.key != row.binding.key ||
            it->second.input != row.input)
            return false;
        it->second.scene.reset();
        it->second.recovery = saved;
        return true;
    };
    if (!remember(*lead, *actor) || !remember(*partner, *target))
        return false;

    if (const auto& layout = aAction.layout)
    {
        if (layout->lead.cell != SubjectId{actor->parentCell->formID} ||
            layout->partner.cell != SubjectId{target->parentCell->formID})
            return false;
        Place(*actor, layout->lead);
        if (!available(*lead, actor) || !available(*partner, target))
            return false;
        Place(*target, layout->partner);
    }
    if (!available(*lead, actor) || !available(*partner, target) || action->IsDeleted() || idle->IsDeleted())
        return false;

    // 38953 runs 32803, the graph event and 39004 directly, using this exact pick.
    TESActionData data(aAction.type, actor, action, target);
    data.eventName.Set(aAction.lead.c_str());
    data.targetEventName.Set(aAction.partner.c_str());
    data.idleForm = idle;
    data.someFlag = aAction.flag ? 1U : 0U;
    // HitFrame can run during the reads and placements above.
    const auto current = Read(aAction.actors.attacker);
    if (!current || current->input != lead->input || !lead->input->Read())
        return false;
    const auto& swing = current->swing;
    if (!aAction.layout && (!swing.admitted || swing.hit || swing.id != aAction.swing ||
                            swing.target != aAction.actors.victim))
        return false;
    Grant grant{data, aAction, aSweep, lead->input};
    const ScopedSet scope(s_grant, &grant);
    ENGINE_FUNCTION(perform, 38953);
    const bool performed = perform(mediator, &data) != 0;
#if COOP_TEST_HARNESS
    if (const auto observe = g_actionObserver.load(); observe && performed)
        observe(data);
#endif
    return performed;
}

void Pairs::Participant(BGSSynchronizedAnimationInstance* apScene, uint32_t aHandle, const BSFixedString* apName)
{
    std::lock_guard guard(m_lock);
    if (m_detached || (s_start && s_start->input != m_input))
        return;
    for (auto& [id, row] : m_actors)
    {
        if (row.binding.handle != aHandle)
            continue;
        // A successful foreign Add supersedes even a scene at the same address.
        row.scene.reset();
        auto* grant = s_start;
        if (grant && (!grant->scene || grant->scene == apScene))
        {
            const auto& action = grant->action;
            const auto& key = row.binding.key;
            if ((apName == &grant->data.eventName && key == action.actors.attacker) ||
                (apName == &grant->data.targetEventName && key == action.actors.victim))
            {
                if (!grant->scene)
                {
                    grant->scene = apScene;
                    grant->id = action.instance;
                }
                NativeInstance instance{grant->id, action.actors, action.action, action.idle};
                row.scene = Scene{apScene, {action.pair, instance}};
                return;
            }
        }
        row.seeded = false;
        row.recovery.reset();
        return;
    }
}

bool Pairs::Layout(BGSSynchronizedAnimationInstance* apScene, Engine::SignatureOf<32792>* apReal)
{
    const ScopedSet scope(s_layout, s_start && s_start->scene == apScene ? s_start : nullptr);
    return apReal(apScene);
}

bool Pairs::SweepClear(bhkCharacterController* apController, const void* apPoint, bool aClear)
{
    const auto* grant = s_layout;
    if (!grant || !apPoint || aClear)
        return aClear;
    const auto& action = grant->action;
    const auto lead = Read(action.actors.attacker);
    const auto partner = Read(action.actors.victim);
    if (!lead || !partner || !lead->scene || !partner->scene || lead->scene->ended || partner->scene->ended ||
        lead->scene->pair.instance.id != grant->id || partner->scene->pair.instance.id != grant->id)
        return false;
    // The support can be either actor. The current layout only approves a partner destination.
    auto* victim = static_cast<Actor*>(*grant->data.target);
    if (*grant->data.actor != lead->identity || victim != partner->identity)
        return false;
    const auto* process = victim->currentProcess;
    if (!process || !process->middleProcess ||
        process->middleProcess->charController != apController)
        return false;
    auto mark = Position(*victim);
    float point[3];
    std::memcpy(point, apPoint, sizeof(point));
    mark.x = point[0];
    mark.y = point[1];
    mark.z = point[2];
    return grant->sweep.Clear({action.pair, action.actors, mark, aClear});
}
} // namespace Coop::Native

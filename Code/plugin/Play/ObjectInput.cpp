#include <Events/EventDispatcher.h>
#include <Forms/Script.h>
#include <Forms/TESBoundObject.h>
#include <Forms/TESGlobal.h>
#include <Forms/TESObjectCELL.h>
#include <Intercepts/Objects.h>
#include <Intercepts/TestConsole.h>
#include <Intercepts/Variables.h>
#include <Intercepts/WorldVisuals.h>
#include <NetImmerse/NiControllerSequence.h>
#include <Play/Death.h>
#include <Play/Followers.h>
#include <Play/Inputs.h>
#include <Play/Quests.h>
#include <PlayerCharacter.h>
#include <SaveLoad.h>
#include <ScopedSet.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Combat/Fighting.h>
#include <adapters/Mounts/Riding.h>
#include <adapters/Physics/Simulation.h>
#include <adapters/Saves/Progress.h>
#include <adapters/Scripts/Dispatch.h>
#include <adapters/World/GlobalForms.h>
#include <adapters/World/LoadedAliases.h>
#include <adapters/World/WorldRefs.h>
#include <animation/ClipHolds.h>
#include <core/Profile.h>
#include <game/GameInput.h>
#include <world/WorldInput.h>
#include <world/rules/Activation.h>
#include <world/rules/Console.h>
#include <world/rules/State.h>
#include <world/rules/Traps.h>
#include <world/rules/Variables.h>
#include <world/rules/Visuals.h>

namespace Coop::Runtime
{
namespace
{
using Native::WorldRefs;

Native::ActorCopies* s_copies{};
ClipHolds<const void*> s_clips;

std::shared_ptr<WorldInput> Input()
{
    const auto queue = ActionInput();
    return queue ? queue->objects.load() : nullptr;
}

thread_local bool s_interpreting{};
thread_local Script* s_console{};

void Compile(Script* apScript, void* apCompiler, uint32_t aName, void* apTarget, Engine::SignatureOf<441582>* apReal)
{
    const ScopedSet active(s_console, aName == 1 ? apScript : nullptr);
    apReal(apScript, apCompiler, aName, apTarget);
}

bool Console(Script* apScript, uint32_t aOpcode, TESObjectREFR* apTarget)
{
    if (!apScript || apScript != s_console || aOpcode < 0x100 || !apScript->text || !apTarget)
        return false;
    const auto input = Input();
    if (!input || (apTarget != PlayerCharacter::Get() && !WorldRefs::Physical(apTarget)))
        return false;
    const auto* function = Script::LookupFunction(aOpcode);
    if (!function || !function->functionName)
        return false;
    const auto edit = ConsoleEdit(function->functionName, apScript->text, apTarget->formID);
    if (!edit)
        return false;
    return input->Console(*edit, edit->op == WorldOp::Place && WorldRefs::LeveledNpc(edit->form));
}

void Wrote(const TESGlobal* apGlobal, float aBefore)
{
    if (!apGlobal || apGlobal->IsConstant())
        return;
    const auto input = Input();
    const auto* script = Native::ActiveScript();
    const bool personal = input ? script && script->personal : Native::SoloCounterWriter();
    if (!input && !personal)
        return;
    if (Native::PointPool(*apGlobal))
    {
        if (input && apGlobal->f != aBefore)
            input->Wrote({apGlobal->formID, false, personal ? apGlobal->f - aBefore : 0.f});
        return;
    }
    if (Native::ObserveCounter(*apGlobal, personal, aBefore))
        Native::SignalProgress();
    if (input)
        input->Wrote({apGlobal->formID, personal});
}

void Points(StatsMenu* apMenu, int32_t aDelta, Engine::SignatureOf<52538>* apReal)
{
    const auto input = Input();
    if (!input)
        return apReal(apMenu, aDelta);
    // 52538 edits one of the two default globals directly, outside 55923 and the interpreter.
    const auto pools = Native::PointPools();
    const float before[]{pools[0] ? pools[0]->f : 0.f, pools[1] ? pools[1]->f : 0.f};
    apReal(apMenu, aDelta);
    if (Input() != input)
        return;
    for (size_t i = 0; i < pools.size(); ++i)
        if (const auto* pool = pools[i]; pool && pool->f != before[i])
            input->Wrote({pool->formID, false, pool->f - before[i]});
}

bool Interpret(void* apContext, Script* apScript, uint32_t aOpcode, TESObjectREFR* apTarget, uint32_t* apLength,
               uint32_t aOffset, uint32_t* apDepth, uint32_t aLine, bool aSkip, bool aScan,
               Engine::SignatureOf<23329>* apReal)
{
    if (!aSkip && !aScan && Console(apScript, aOpcode, apTarget))
        return true;
    const ScopedSet active(s_interpreting, !aSkip && !aScan);
    const auto* assigned = aOpcode == 0x15 ? Native::Assigned(apScript, aOpcode, aOffset, aSkip, aScan, &GlobalTarget)
                                           : nullptr;
    const float before = assigned ? assigned->f : 0.f;
    const bool ran = apReal(apContext, apScript, aOpcode, apTarget, apLength, aOffset, apDepth, aLine, aSkip, aScan);
    if (assigned)
        Wrote(assigned, before);
    return ran;
}

void Visual(const auto& aRead)
{
    const auto* script = Native::ActiveScript();
    if (!script && !s_interpreting)
        return;
    const auto input = Input();
    if (!input || !RelayVisual(input->Hosting(), s_interpreting, script != nullptr, script && script->personal))
        return;
    if (auto cue = aRead())
    {
        if (script)
            cue->viewer = script->line.character;
        input->Visual(*cue);
    }
}

bool Activate(TESObjectREFR* apRef, TESObjectREFR* apSource, uint8_t aFlag, TESBoundObject* apObject, int32_t aCount,
              char aDefault, Engine::SignatureOf<19796>* apReal)
{
    const auto original = [&] { return apReal(apRef, apSource, aFlag, apObject, aCount, aDefault); };
    if (aDefault || apObject || !apSource || apSource != PlayerCharacter::Get())
        return original();
    // A tap reaches 19796 (including OnActivate) before 24715. A hold grabs separately in 42420.
    if (PressPlayer(apRef, apSource))
        return true;
    if (const auto press = PressFollower(apRef))
        return *press;
    const auto controls = ActionInput();
    const auto input = controls ? controls->objects.load() : nullptr;
    if (!input || !WorldRefs::Physical(apRef))
        return original();
    if (!controls->CanControl())
        return false;
    const auto before = WorldRefs::Press(*apRef);
    const auto step = input->Press(before);
    if (step == PressStep::Refuse || step == PressStep::Order)
        return step == PressStep::Order;
    if (input->Hosting() || (!before.locked && before.kind != ObjectKind::Chest))
        return original();
    const Native::HeldObject target({before.form, apRef->GetHandle().handle.iBits});
    const bool result = original();
    if (auto* ref = target.Get(); ref && !ref->IsDeleted())
        input->FinishLocal(before, WorldRefs::Press(*ref));
    return result;
}

void Pick(void* apMenu, Engine::SignatureOf<51968>* apReal)
{
    const auto input = Input();
    if (!input || input->Hosting())
        return apReal(apMenu);
    const Native::HeldObject target(WorldRefs::PickTarget());
    auto* ref = target.Get();
    if (!ref)
        return apReal(apMenu);
    const auto before = WorldRefs::Press(*ref);
    apReal(apMenu);
    if (auto* after = target.Get(); after && !after->IsDeleted())
        input->FinishLocal(before, WorldRefs::Press(*after));
}

void LockChanged(TESObjectREFR* apRef)
{
    const auto input = Input();
    if (input && input->Hosting() && WorldRefs::Physical(apRef))
        input->Changed(apRef->formID, ObjectLocked);
}

void Open(TESObjectREFR* apRef, bool aOpen)
{
    const auto input = Input();
    if (!input || !WorldRefs::Physical(apRef))
        return;
    if (input->Hosting())
        input->Changed(apRef->formID, ObjectOpen);
    else if (!aOpen && !WorldRefs::applying && apRef->baseForm->formType == FormType::Container)
        input->Lid(apRef->formID, false);
}

void Snap(TESObjectREFR* apRef, NiControllerSequence* apTo)
{
    if (apTo && Input() && WorldRefs::Physical(apRef))
        if (const auto offset = EndKey(apTo->cycleType, apTo->frequency, apTo->endKeyTime))
            WorldRefs::Finish(*apRef, *apTo, *offset);
}

void Animation(TESObjectREFR* apRef, std::string_view aName)
{
    const auto input = Input();
    if (!input || !input->Hosting() || aName.empty() || !WorldRefs::Physical(apRef))
        return;
    if (auto* node = apRef->GetNiNode())
        s_clips.Hold(node, std::chrono::steady_clock::now());
    input->Animate(apRef->formID, std::string(aName));
}

void Damage(TESObjectREFR* apRef, float aDamage, bool aAllow, Engine::SignatureOf<19526>* apReal)
{
    const auto input = Input();
    if (!input || WorldRefs::applying || !WorldRefs::Physical(apRef))
        return apReal(apRef, aDamage, aAllow);
    if (const auto* actor = Native::Fighting::Swinger(); actor && s_copies->Owns(actor))
        return;
    const auto before = WorldRefs::Health(*apRef);
    apReal(apRef, aDamage, aAllow);
    const auto after = WorldRefs::Health(*apRef);
    if (ProposeDamage(before, after))
    {
        input->Changed(apRef->formID, ObjectHealth | ObjectFlags);
        input->Damage(apRef->formID, after);
    }
}

bool Contact(const TESTrapHitEvent* apEvent)
{
    const auto input = Input();
    if (!input || !apEvent || !apEvent->trap || !apEvent->target || apEvent->target->formType != Actor::Type)
        return false;
    auto* target = static_cast<Actor*>(apEvent->target);
    const auto seen = s_copies->ReadSimulation(target);
    const auto horse = Native::Riding::Driving(target) ? seen.copy : std::nullopt;
    const bool owned =
        input->Hosting() ? !seen.copy && !seen.following : target == PlayerCharacter::Get() || horse.has_value();
    const auto step = ContactStep(input->Hosting(), owned, WorldRefs::relaying);
    if (step == TrapStep::Send && !target->IsDead() && apEvent->type <= TESTrapHitEvent::kHit)
    {
        auto contact = WorldRefs::Contact(*apEvent, HasTrapVectors(static_cast<TrapTouch::Kind>(apEvent->type)));
        if (horse)
            contact.target = horse->body;
        input->Touch(contact);
    }
    return step != TrapStep::Native;
}

bool Hit(Actor* apActor, const TrapData& aData)
{
    const auto input = Input();
    if (!input || (WorldRefs::relaying && !input->Hosting()) || !apActor)
        return false;
    const auto copy = s_copies->Key(apActor);
    const auto step = HitStep(input->Hosting(), !copy);
    if (step == TrapStep::Send && copy)
        input->Blow(WorldRefs::Blow(aData, copy->body));
    return step != TrapStep::Native;
}

void Changed(const TESForm* apForm, uint32_t aFlags)
{
    if (!apForm || (apForm->formType != FormType::Reference && apForm->formType != FormType::Cell &&
                    apForm->formType != FormType::PlacedHazard))
        return;
    const auto fields = RecordedFields(apForm->formType == FormType::Cell, aFlags);
    if (fields)
        if (const auto input = Input(); input && (input->Hosting() || !WorldRefs::applying))
            input->Changed(apForm->formID, fields);
    // PickLeveledBase 20232 marks the base change: the host's pick goes to every game, a guest's own re-applies it.
    if ((aFlags & TESObjectREFR::CHANGE_REFR_BASEOBJECT) && Native::PlacedItems::LeveledPlacement(apForm))
        if (const auto queue = ActionInput())
            queue->picks.Post(SubjectId{apForm->formID});
}

void Removed(uint32_t aForm, uint32_t aFlags)
{
    // The map can be locked here. Resolve the number only between frames.
    const auto fields = ChangedFields(aFlags) | RecordedFields(true, aFlags);
    if (fields)
        if (const auto input = Input(); input && (input->Hosting() || !WorldRefs::applying))
            input->Changed(aForm, fields);
}

void Moved(TESObjectREFR* apRef)
{
    if (apRef)
        QuestMoved(apRef->formID);
    if (apRef && (apRef->formType == FormType::Reference || apRef->formType == FormType::PlacedHazard))
        if (const auto input = Input())
            input->Changed(apRef->formID, ObjectMove);
}

void Blast(const TESForm* apBase, const NiPoint3* apPoint, const TESObjectCELL* apCell, const TESWorldSpace* apWorld)
{
    if (WorldRefs::applying)
        return;
    if (const auto input = Input())
        if (const auto* game = BGSSaveLoadGame::Get(); game && !game->IsSavingOrLoading())
            if (const auto blast = WorldRefs::Blast(apBase, apPoint, apCell, apWorld))
                input->Blast(*blast);
}

void Created(uint32_t aHandle, bool aExplosion)
{
    if (!aHandle || WorldRefs::applying)
        return;
    if (const auto input = Input())
        if (const auto* game = BGSSaveLoadGame::Get(); game && !game->IsSavingOrLoading())
            input->Created(WorldRefs::Spawned(aHandle), aExplosion ? ObjectOrigin::Explosion : ObjectOrigin::Placed);
}

} // namespace

WorldPort& ObjectPort(Native::ActorCopies& aActors)
{
    static WorldRefs objects(aActors, &RecordedFields, &NextDamage);
    return objects;
}

void DetachObjects()
{
    s_clips.Clear();
}

void ConnectObjects(Native::ActorCopies& aActors, const Native::Simulation& aBodies)
{
    s_copies = &aActors;
    Hooks::SetConsoleLine(&Compile);
    Hooks::SetVariableCallbacks({.wrote = &Wrote, .points = &Points, .operation = &Interpret});
    Hooks::SetWorldVisualCallbacks({
        .play = [](BSTempEffect* apEffect) { Visual([&] { return WorldRefs::StartVisual(apEffect); }); },
        .stop = [](TESObjectREFR* apRef, TESForm* apForm) {
            Visual([&] { return std::optional{WorldRefs::StopVisual(apRef, apForm)}; });
        },
        .clear = [] { Visual([] { return std::optional{VisualCue{.stop = true, .clear = true}}; }); },
    });
    Hooks::SetObjectCallbacks({
        .choice = [](uint32_t aHandle) {
            if (!ActionInput())
                return false;
            const Native::Reference target(aHandle);
            return PressPlayer(target.Get(), PlayerCharacter::Get());
        },
        .activate = &Activate,
        .pick = &Pick,
        .lock = &LockChanged,
        .open = &Open,
        .snap = &Snap,
        .animation = &Animation,
        .held = [](const void* apNode) {
            return s_clips.HeldIfActive(apNode, [] { return std::chrono::steady_clock::now(); }) && Input() != nullptr;
        },
        .damage = &Damage,
        .repair =
            [](TESObjectREFR* apRef) {
                if (const auto input = Input(); input && WorldRefs::Physical(apRef))
                    input->Changed(apRef->formID, ObjectHealth | ObjectFlags);
            },
        .contact = &Contact,
        .hit = &Hit,
        .loaded = [](const TESObjectCELL* apCell) {
            if (const auto input = Input(); input && apCell->IsInterior())
                input->Loaded(apCell->formID);
            if (const auto queue = ActionInput())
                queue->cellLoaded.store(true);
        },
    });
    static const auto& bodies = aBodies;
    static_assert(sizeof(Hooks::AliasWalk) >= Native::kAliasWalkBytes &&
                  alignof(Hooks::AliasWalk) >= alignof(void*));
    Hooks::SetReferenceCallbacks({
        .beginAliases = [](ExtraAliasInstanceArray* apArray, Hooks::AliasWalk& aWalk) {
            Native::BeginAliases(apArray, aWalk.bytes);
        },
        .endAliases = [](ExtraAliasInstanceArray* apArray, Hooks::AliasWalk& aWalk) {
            Native::EndAliases(apArray, aWalk.bytes);
        },
        .removeAlias = &Native::RemoveLoadedAlias,
        .changed =
            [](const TESForm* apForm, uint32_t aFlags, bool aRecorded) {
                if (aRecorded)
                    bodies.Change(apForm, aFlags);
                QuestChange(apForm, aFlags);
                Changed(apForm, aFlags);
                MapChanged(apForm, aFlags);
            },
        .removed = &Removed,
        .moved =
            [](TESObjectREFR* apRef, char aAxis, bool aFollowingNode) {
                // The loaded-state bit suppresses AddChange after the first move.
                bodies.Change(apRef, TESObjectREFR::CHANGE_REFR_MOVE, aAxis, aFollowingNode);
                Moved(apRef);
            },
        .followNode =
            [](const bhkNiCollisionObject* apObject, bool aBegin) {
                PROFILE_ZONE("FollowNode");
                bodies.FollowNode(apObject, aBegin);
            },
        .created = &Created,
        .blast = &Blast,
    });
}
} // namespace Coop::Runtime

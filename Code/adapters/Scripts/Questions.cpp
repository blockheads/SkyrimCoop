#include <Forms/BGSLocation.h>
#include <Forms/TESWorldSpace.h>
#include <Misc/GameVM.h>
#include <RTTI.h>
#include <adapters/Scripts/CallScope.h>
#include <adapters/Scripts/Dispatch.h>
#include <adapters/Scripts/Players.h>
#include <limits>

namespace Coop::Native
{
namespace
{
TESForm* Form(const BSScript::Variable* apValue)
{
    auto* object = apValue ? apValue->GetObject() : nullptr;
    const uint64_t handle = object ? object->GetHandle() : 0;
    return BSScript::IsFormHandle(handle) ? TESForm::GetById(BSScript::FormIdOfHandle(handle)) : nullptr;
}

TESForm* Place(NativeTask aTask, Actor& aPlayer)
{
    if (aTask == NativeTask::WorldSpace)
        return aPlayer.GetWorldSpace();
    if (aTask == NativeTask::ParentCell)
        return aPlayer.GetParentCellEx();
    return aPlayer.GetCurrentLocation();
}

struct Asker
{
    TESObjectREFR* source{};
    TESForm* place{};
};

Asker Asking(const ScriptView& aView, BSScript::StackFrame* apFrame, NativeTask aTask)
{
    Asker asker;
    for (auto* frame = apFrame; frame && !asker.place; frame = frame->pPrevious)
    {
        auto* self = Form(&frame->self);
        if (!asker.source && self && !SpatialQuestion::Player(aView, self->formID))
            asker.source = Cast<TESObjectREFR>(self);
        const auto count = frame->pFunction ? frame->pFunction->GetParamCount() : 0u;
        const auto page = count ? frame->GetPageForFrame() : 0u;
        for (uint32_t i = 0; i < count && !asker.place; ++i)
        {
            auto* arg = Form(frame->GetStackFrameVariable(i, page));
            if (!arg)
                continue;
            if (aTask == NativeTask::WorldSpace)
                asker.place = Cast<TESWorldSpace>(arg);
            else if (aTask == NativeTask::ParentCell)
                asker.place = Cast<TESObjectCELL>(arg);
            else
                asker.place = Cast<BGSLocation>(arg);
        }
    }
    return asker;
}

float Distance(TESObjectREFR* apFrom, TESObjectREFR* apTo)
{
    ENGINE_FUNCTION(distance, 19823);
    return apFrom && apTo ? distance(apFrom, apTo, true, false) : std::numeric_limits<float>::max();
}
} // namespace

std::optional<BSScript::CallResult> Dispatch::Question(ScriptCallbacks& aCalls, const ScriptView& aView,
                                                       const NativePlan& aPlan, uint32_t aSelf, uint32_t aOther,
                                                       BSScript::Stack& aStack, BSScript::IVirtualMachine* apVm)
{
    const auto query = ScriptQuestion::Ask(aView, aPlan.cause, aPlan.task, aSelf, aOther);
    if (query.test == SpatialTest::None)
        return {};
    constexpr auto done = BSScript::CallResult::kCompleted;
    auto& result = aStack.returnValue;
    if (query.test == SpatialTest::Place)
    {
        if (aPlan.task == NativeTask::Interior || aPlan.task == NativeTask::Location)
        {
            auto* location = aOther ? Cast<BGSLocation>(TESForm::GetById(aOther)) : nullptr;
            const auto present = Measure(m_actors, aView, {}, query.test, [&](Actor* actor) {
                if (aPlan.task == NativeTask::Location)
                    return location && location->Holds(Cast<BGSLocation>(actor->GetCurrentLocation()));
                auto* cell = actor->GetParentCellEx();
                return cell && cell->IsInterior();
            });
            result.Set(present != 0.);
            return done;
        }

        const auto asker = Asking(aView, aStack.pTop->pPrevious, aPlan.task);
        PlaceChoice choice;
        TESForm* place{};
        Measure(m_actors, aView, {}, query.test, [&](Actor* actor) {
            auto* current = Place(aPlan.task, *actor);
            bool named = asker.place && asker.place == current;
            if (asker.place && aPlan.task == NativeTask::CurrentLocation)
                named = static_cast<BGSLocation*>(asker.place)->Holds(Cast<BGSLocation>(current));
            if (choice.Prefer(named, Distance(asker.source, actor)))
                place = current;
            return false;
        });
        result.SetForm(place, apVm);
        return done;
    }

    const auto id = query.subject ? aOther : aSelf;
    auto* ref = id ? Cast<TESObjectREFR>(TESForm::GetById(id)) : nullptr;
    if (!ref)
        return {};
    if (query.test == SpatialTest::Distance)
    {
        const double value = Measure(m_actors, aView, {}, query.test, [&](Actor* actor) {
            return query.subject ? Distance(actor, ref) : Distance(ref, actor);
        });
        result.Set(static_cast<float>(value));
        return done;
    }
    if (!query.subject)
    {
        auto* npc = Cast<Actor>(ref);
        if (!npc)
            return {};
        const double value = Measure(m_actors, aView, {}, query.test, [&](Actor* actor) {
            bool used{};
            return npc->HasLineOfSight(actor, used);
        });
        result.Set(value != 0.);
        return done;
    }

    const SightQuestion sight{SightQuestion::Target(aView, id), query.only};
    const auto* own = SpatialQuestion::Player(aView, 0x14);
    auto* player = PlayerCharacter::Get();
    bool used{};
    const bool local = own && sight.Asks(*own) && player && player->HasLineOfSight(ref, used);
    if (const auto answer = aCalls.sight.Read(aView, sight, local))
    {
        result.Set(*answer);
        return done;
    }

    const auto* game = GameVM::Get();
    if (!game || !apVm || game->virtualMachine != apVm || !aStack.stackId)
    {
        result.Set(false);
        return done;
    }
    // Register the latent wait before the frame thread can see it. Replacement retires the old VM.
    const WaitingStack waiting{aStack.stackId, Papyrus::Key(&aStack), Papyrus::Key(apVm)};
    reinterpret_cast<BSScript::VirtualMachine*>(apVm)->WaitOnLatent(waiting.number);
    if (aCalls.sight.Wait(waiting, sight) == ScriptPost::Refused)
        Resume(waiting, false);
    return BSScript::CallResult::kInProgress;
}
} // namespace Coop::Native

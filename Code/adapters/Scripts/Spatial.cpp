#include <Components/TESCondition.h>
#include <Forms/TESQuest.h>
#include <Misc/BGSStoryEvent.h>
#include <ScopedSet.h>
#include <adapters/Dialogue/Conversations.h>
#include <adapters/Scripts/Dispatch.h>
#include <adapters/Scripts/Players.h>
#include <utility>

namespace Coop::Native
{
namespace
{
struct PhaseCheck
{
    const TESCondition* list{};
    bool waiting{};
};
thread_local PhaseCheck* s_start;

struct Walk
{
    const ConditionCheckParams* params{};
    ConditionPass pass;
};

struct Reading
{
    ScriptCallbacks& calls;
    const ScriptView& view;
    SpatialQuestion question;
    ActorLife only;
    bool location{}, waiting{};
};

thread_local const ConditionCheckParams* s_worldParams;
thread_local Walk* s_walk;
thread_local Reading* s_reading;

ConditionKey Identity(const TESCondition& aList, const ConditionCheckParams& aParams)
{
    const auto* line = ActiveLine();
    const auto* script = ActiveScript();
    return {reinterpret_cast<uintptr_t>(aList.pHead),
            reinterpret_cast<uintptr_t>(aParams.packageDataList),
            reinterpret_cast<uintptr_t>(aParams.unk20),
            aParams.actionRef ? aParams.actionRef->GetHandle().handle.iBits : 0,
            aParams.targetRef ? aParams.targetRef->GetHandle().handle.iBits : 0,
            aParams.quest ? aParams.quest->formID : 0,
            aParams.questStartEvent ? aParams.questStartEvent->id : 0,
            line ? line->line.character : script ? script->line.character : ActorLife{}};
}

bool AsksSight(const TESCondition& aList)
{
    for (auto* item = aList.pHead; item; item = item->next)
        if (item->function == 27)
            return true;
    return false;
}
} // namespace

bool Dispatch::Phase(BGSScenePhase* apPhase, BGSScene* apScene, uint32_t aIndex, Engine::SignatureOf<24304>* apReal)
{
    PhaseCheck start{&apPhase->start};
    const ScopedSet scope(s_start, &start);
    // 24126 advances past an unstarted phase on false. True keeps it selected for the next update.
    return apReal(apPhase, apScene, aIndex) || start.waiting;
}

bool Dispatch::List(const TESCondition* apList, ConditionCheckParams& aParams, Engine::SignatureOf<29889>* apReal)
{
    // 29888 also visits 29924, including for crafting, perks and the stats menu.
    const ScopedSet<const ConditionCheckParams*> world(s_worldParams, &aParams);
    if (!apList || !AsksSight(*apList))
        return apReal(apList, aParams);
    const auto calls = Active();
    if (!calls)
        return apReal(apList, aParams);
    const auto view = calls->View();
    if (view->local != view->host)
        return apReal(apList, aParams);

    const auto key = Identity(*apList, aParams);
    Walk walk{&aParams, calls->sight.Begin(key)};
    const ScopedSet scope(s_walk, &walk);
    const bool passed = apReal(apList, aParams);
    if (!walk.pass.waiting)
        return passed;
    if (s_start && s_start->list == apList)
        s_start->waiting = true;
    calls->sight.Defer(key, std::move(walk.pass));
    return false;
}

bool Dispatch::Condition(const TESConditionItem* apItem, ConditionCheckParams& aParams,
                         Engine::SignatureOf<29924>* apReal)
{
    if (s_worldParams != &aParams && !aParams.questStartEvent && !ActiveLine() && !ActiveScript())
        return apReal(apItem, aParams);
    if (!s_walk || s_walk->params != &aParams || !apItem)
        return Evaluate(apItem, aParams, apReal);
    const auto item = reinterpret_cast<uintptr_t>(apItem);
    if (const auto result = s_walk->pass.Replay(item, aParams.unk28))
        return *result;
    const bool passed = Evaluate(apItem, aParams, apReal);
    return s_walk->pass.Record(item, passed, aParams.unk28);
}

bool Dispatch::Spatial(const TESConditionItem& aItem, ConditionCheckParams& aParams, Engine::SignatureOf<29924>* apReal,
                       SpatialQuestion aTest, ScriptCallbacks& aCalls, const ScriptView& aView, ActorLife aOnly)
{
    Reading read{aCalls, aView, aTest, aOnly, aItem.function == 603 || aItem.function == 604};
    const ScopedSet scope(s_reading, &read);
    const bool result = apReal(&aItem, aParams);
    if (!read.waiting)
        return result;
    if (s_walk && s_walk->params == &aParams)
        s_walk->pass.waiting = true;
    return false;
}

// 29924 has resolved the run-on reference, swapped operands, aliases, event and package slots.
// Return the raw number here. Skyrim applies the global/constant and comparison just once.
bool Dispatch::Command(TESObjectREFR* apSubject, void* apFirst, void* apSecond, double* apResult,
                       ConditionCommand* apReal)
{
    auto* read = s_reading;
    if (!read || read->location || !apResult)
        return apReal(apSubject, apFirst, apSecond, apResult);
    const ScopedSet<Reading*> scope(s_reading, nullptr);
    auto* player = PlayerCharacter::Get();
    const auto& question = read->question;
    const bool subject = player && apSubject == player;
    const bool first = player && question.firstReference && apFirst == player;
    const bool second = player && question.secondReference && apSecond == player;
    const auto* viewer = question.test == SpatialTest::Sight && apSubject
                             ? SpatialQuestion::Player(read->view, apSubject->formID)
                             : nullptr;
    if (viewer && apFirst && !first)
    {
        if (viewer->copy && (apSubject->formType != Actor::Type ||
                             m_actors.Key(static_cast<Actor*>(apSubject)) != viewer->copy))
            return apReal(apSubject, apFirst, apSecond, apResult);
        auto* target = static_cast<TESObjectREFR*>(apFirst);
        const SightQuestion sight{SightQuestion::Target(read->view, target->formID),
                                  subject ? read->only : viewer->body};
        double local{};
        const auto* own = SpatialQuestion::Player(read->view, 0x14);
        if (own && sight.Asks(*own))
            apReal(apSubject, apFirst, apSecond, &local);
        const auto answer = read->calls.sight.Read(read->view, sight, local != 0.);
        read->waiting = !answer;
        *apResult = answer.value_or(false) ? 1. : 0.;
        return true;
    }

    if (!subject && !first && !second)
        return apReal(apSubject, apFirst, apSecond, apResult);
    *apResult = Measure(m_actors, read->view, read->only, question.test, [&](Actor* actor) {
        auto* source = subject ? actor : apSubject;
        auto* argument = first ? actor : apFirst;
        if (question.test == SpatialTest::Distance && source && argument)
        {
            // 21405 normally skips the world check for persistent references.
            ENGINE_FUNCTION(distance, 19823);
            return static_cast<double>(distance(source, static_cast<TESObjectREFR*>(argument), true, false));
        }
        double value{};
        apReal(source, argument, second ? actor : apSecond, &value);
        return value;
    });
    return true;
}

bool Dispatch::Location(TESObjectREFR* apSubject, TESObjectREFR* apOther, void* apKeyword,
                        Engine::SignatureOf<21801>* apReal)
{
    auto* read = s_reading;
    if (!read || !read->location)
        return apReal(apSubject, apOther, apKeyword);
    auto* player = PlayerCharacter::Get();
    if (!player || (apSubject != player && apOther != player))
        return apReal(apSubject, apOther, apKeyword);
    const ScopedSet<Reading*> scope(s_reading, nullptr);
    return Measure(m_actors, read->view, read->only, SpatialTest::Place, [&](Actor* actor) {
        return apReal(apSubject == player ? actor : apSubject, apOther == player ? actor : apOther, apKeyword);
    }) != 0.;
}
} // namespace Coop::Native

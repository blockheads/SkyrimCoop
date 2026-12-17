#include <Components/TESCondition.h>
#include <ScopedSet.h>
#include <adapters/Dialogue/Conversations.h>
#include <adapters/Scripts/Dispatch.h>
#include <adapters/Scripts/Players.h>
#include <new>
#include <type_traits>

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
    bool waiting{};
    Walk* previous{};
};
static_assert(sizeof(Walk) <= Dispatch::kWalkBytes && alignof(Walk) <= alignof(void*));
static_assert(std::is_trivially_destructible_v<Walk>);

struct Reading
{
    ScriptCallbacks& calls;
    const ScriptView& view;
    SpatialQuestion question;
    ActorLife only;
    bool location{}, waiting{};
};

thread_local Walk* s_walk;
thread_local Reading* s_reading;
} // namespace

bool Dispatch::Phase(BGSScenePhase* apPhase, BGSScene* apScene, uint32_t aIndex, Engine::SignatureOf<24304>* apReal)
{
    PhaseCheck start{&apPhase->start};
    const ScopedSet scope(s_start, &start);
    // 24126 advances past an unstarted phase on false. True keeps it selected for the next update.
    return apReal(apPhase, apScene, aIndex) || start.waiting;
}

bool Dispatch::BeginList(const TESCondition* apList, const ConditionCheckParams& aParams, void* apSlot)
{
    if (!apList || !Active())
        return false;
    // 29888 also visits 29924 for crafting, perks and the stats menu. Mark just this native walk.
    s_walk = new (apSlot) Walk{&aParams, false, s_walk};
    return true;
}

bool Dispatch::EndList(const TESCondition* apList, bool aPassed, void* apSlot)
{
    auto* walk = std::launder(static_cast<Walk*>(apSlot));
    s_walk = walk->previous;
    if (!walk->waiting)
        return aPassed;
    if (s_start && s_start->list == apList)
        s_start->waiting = true;
    return false;
}

std::optional<bool> Dispatch::Condition(const TESConditionItem* apItem, ConditionCheckParams& aParams,
                                        Engine::SignatureOf<29924>* apReal)
{
    if (s_walk && s_walk->params == &aParams)
    {
        // A negation or later OR alternative must not turn an unanswered read into a passing list.
        if (s_walk->waiting)
            return false;
    }
    else if (!aParams.questStartEvent && !ActiveLine() && !ActiveScript())
        return {};
    return Evaluate(apItem, aParams, apReal);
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
        s_walk->waiting = true;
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

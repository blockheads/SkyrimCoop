#include <Intercepts/Quests.h>
#include <Play/Inputs.h>
#include <Play/Quests.h>
#include <PlayerCharacter.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Quests/Journal.h>
#include <adapters/Quests/Story.h>
#include <game/GameInput.h>
#include <quests/QuestInput.h>
#include <quests/rules/Journal.h>

namespace Coop::Runtime
{
namespace
{
const Native::ActorCopies* s_actors{};

std::shared_ptr<QuestInput> HostInput()
{
    const auto game = ActionInput();
    const auto input = game ? game->quests.load() : nullptr;
    return input && input->host ? input : nullptr;
}

void Changed(uint32_t aQuest, bool aReset = false)
{
    if (aReset)
        LoadingQuestReset(aQuest);
    if (const auto input = HostInput())
        input->Changed(aQuest);
}

void Objective(const ObjectiveEvent& aEvent)
{
    if (aEvent.objective && aEvent.objective->parent && aEvent.newState <= 5)
        if (const auto input = HostInput())
            input->Notice({aEvent.objective->parent->formID, aEvent.objective->index,
                           static_cast<uint8_t>(aEvent.newState), true});
}

StageAction StageFor(uint32_t aQuest, bool aReplay, const std::shared_ptr<QuestInput>& aInput)
{
    return DecideStage(aInput && aInput->host, aInput && aInput->Shared(aQuest), aReplay);
}

bool RefuseWrite(uint32_t aQuest)
{
    const auto game = ActionInput();
    return StageFor(aQuest, Native::Journal::Replaying(), game ? game->quests.load() : nullptr) == StageAction::Withhold;
}

bool AliasCandidate(const TESObjectREFR* apRef)
{
    // Compared, never read: the engine offers every reference in the game, and most are not in the cache.
    const auto* actor = static_cast<const Actor*>(apRef);
    return AliasFillCandidate(actor == PlayerCharacter::Get(), s_actors && s_actors->PlayerCopy(actor));
}

bool Stage(const TESQuestStageEvent& aEvent)
{
    const auto game = ActionInput();
    const auto input = game ? game->quests.load() : nullptr;
    const auto action = StageFor(aEvent.formId, Native::Journal::IsReplay(aEvent), input);
    if (action == StageAction::Observe)
        input->Notice({aEvent.formId, aEvent.stageId, aEvent.item});
    if (action != StageAction::Withhold)
        return false;
    Native::Journal::FinishItem(aEvent);
    return true;
}

std::optional<RoleAddress> DisplayedRole(uint32_t aQuest, uint32_t aSlot)
{
    const auto game = ActionInput();
    const auto input = game ? game->quests.load() : nullptr;
    return input && !input->host ? input->Role(aQuest, aSlot) : std::nullopt;
}

std::optional<uint32_t> Reference(uint32_t aQuest, uint32_t aSlot)
{
    if (const auto role = DisplayedRole(aQuest, aSlot))
        return role->handle;
    return {};
}

std::optional<BGSLocation*> Location(uint32_t aQuest, uint32_t aSlot)
{
    if (const auto role = DisplayedRole(aQuest, aSlot))
        return Native::Journal::Location(role->location);
    return {};
}

void Queued(const BGSStoryEvent& aEvent)
{
    const auto game = ActionInput();
    const auto input = game ? game->quests.load() : nullptr;
    if (!input || input->host || Native::Journal::Replaying())
        return;
    if (const auto calls = game->ActiveScripts())
    {
        const auto view = calls->View();
        if (!view->party.empty())
            if (auto story = Native::ObserveStory(aEvent))
                input->deeds.Post({view->party.front().body, std::move(*story)});
    }
}

uint64_t Visit(void* apManager, const BGSStoryEvent* apEvent, void* apTimer, bool* apTimedOut, bool* apA, bool* apB,
               void* apQuests, Engine::SignatureOf<32372>* apReal)
{
    const auto original = [&] { return apReal(apManager, apEvent, apTimer, apTimedOut, apA, apB, apQuests); };
    const auto game = ActionInput();
    const auto input = game ? game->quests.load() : nullptr;
    const auto calls = game ? game->ActiveScripts() : nullptr;
    if (!input || !apEvent || !apTimedOut)
        return original();
    const auto visit = Native::VisitStory(*apEvent);
    const auto choice = calls ? input->Begin(visit, *calls->View()) : StoryChoice{input->host};
    if (!choice.process)
    {
        *apTimedOut = false;
        input->Done(visit.id);
        return 0;
    }
    const Native::StoryScope scope(choice.cause ? &*choice.cause : nullptr);
    const auto result = original();
    if (!*apTimedOut)
        input->Done(visit.id);
    return result;
}
} // namespace

void QuestMoved(uint32_t aForm)
{
    if (aForm && aForm != kPlayerRef)
        if (const auto input = HostInput())
            input->Moved(aForm);
}

void QuestChange(const TESForm* apForm, uint32_t aFlags)
{
    if (!apForm)
        return;
    if (apForm->formType == FormType::Quest)
        Changed(apForm->formID);
    else if ((aFlags & (TESObjectREFR::CHANGE_REFR_MOVE | TESObjectREFR::CHANGE_REFR_CELL_CHANGED)) &&
             (apForm->formType == FormType::Reference || apForm->formType == FormType::Character))
        QuestMoved(apForm->formID);
}

QuestPort& QuestJournal(Native::ActorCopies& aActors)
{
    static Native::Journal journal(aActors, &PackStory, &StepObjective);
    return journal;
}

void ConnectQuests(const Native::ActorCopies& aActors)
{
    s_actors = &aActors;
    Hooks::SetQuestCallbacks({&Changed, &QuestMoved, &Objective, &Stage, &RefuseWrite, &AliasCandidate, &Reference,
                              &Location, &Queued, &Visit});
}
} // namespace Coop::Runtime

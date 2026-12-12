#include <Intercepts/Quests.h>
#include <Play/Inputs.h>
#include <Play/Quests.h>
#include <adapters/Quests/Journal.h>
#include <adapters/Quests/Story.h>
#include <game/GameInput.h>
#include <quests/QuestInput.h>
#include <quests/rules/Journal.h>

namespace Coop::Runtime
{
namespace
{
std::shared_ptr<QuestInput> HostInput()
{
    const auto game = ActionInput();
    const auto input = game ? game->quests.load() : nullptr;
    return input && input->host ? input : nullptr;
}

void Changed(uint32_t aQuest)
{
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

bool Stage(const TESQuestStageEvent& aEvent)
{
    // A synchronous callback must finish even if a reentrant load just withdrew the seat.
    if (Native::Journal::FinishItem(aEvent))
        return true;
    if (const auto input = HostInput())
        input->Notice({aEvent.formId, aEvent.stageId, aEvent.item});
    return false;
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
    if (!input || !calls || !apEvent || !apTimedOut)
        return original();
    const auto visit = Native::VisitStory(*apEvent);
    const auto choice = input->Begin(visit, *calls->View());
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
    if (aForm && aForm != 0x14)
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
    static Native::Journal journal(aActors, &PackStory, &ObjectiveIn);
    return journal;
}

void ConnectQuests()
{
    Hooks::SetQuestCallbacks({&Changed, &QuestMoved, &Objective, &Stage, &Native::Journal::Replaying, &Queued, &Visit});
}
} // namespace Coop::Runtime

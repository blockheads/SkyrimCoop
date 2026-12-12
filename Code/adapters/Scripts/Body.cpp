#include <Forms/TESQuest.h>
#include <Misc/GameVM.h>
#include <PlayerCharacter.h>
#include <TES.h>
#include <TimeManager.h>
#include <adapters/Saves/Personal.h>
#include <adapters/Scripts/Body.h>
#include <adapters/Scripts/Dispatch.h>
#include <atomic>
#include <cmath>
#include <spdlog/spdlog.h>

namespace Coop::Native
{
namespace
{
std::atomic<uint64_t> s_skipped{};

void SkipState(const char* apOperation)
{
    if (s_skipped.fetch_add(1, std::memory_order_relaxed) == 0)
        spdlog::warn("Cannot {} personal script state. Continuing with the rest of the character. "
                     "Further skips are counted.", apOperation);
}

struct BodyArguments final : BSScript::IFunctionArguments
{
    explicit BodyArguments(BSScript::IVirtualMachine& aVm) : vm(aVm) {}
    BSScript::IVirtualMachine& vm;
    bool player{};
    float hours{};
    int32_t stage{};

    bool Prepare(Statement* apArguments) const noexcept override
    {
        if (!apArguments->SetSize(player || hours > 0 || stage ? 1U : 0U))
            return false;
        if (player)
        {
            apArguments->vars->SetActor(PlayerCharacter::Get(), &vm);
            return apArguments->vars->GetObject() != nullptr;
        }
        if (hours > 0)
            apArguments->vars->Set(hours);
        else if (stage)
            apArguments->vars->Set(stage);
        return true;
    }
};

constexpr auto vampireScript = "PlayerVampireQuestScript";

struct Vampire
{
    Vampire()
    {
        const auto* game = GameVM::Get();
        vm = game ? game->virtualMachine : nullptr;
        auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
        const auto* form = TESForm::GetById(kVampireQuest);
        if (!policy || !form || form->formType != FormType::Quest || form->IsDeleted())
            return;
        handle = policy->GetHandleForObject(static_cast<uint32_t>(form->formType), form);
        if (handle && handle != policy->EmptyHandle())
            vm->FindBoundObject(handle, vampireScript, &object);
    }
    NO_COPY_MOVE(Vampire);
    ~Vampire()
    {
        if (object)
            object->DecRef();
    }

    bool Queue(const char* apMethod, bool aPlayer = false, float aHours = 0)
    {
        if (!object || (aPlayer && !PlayerCharacter::Get()))
            return false;
        BodyArguments args(*vm);
        args.player = aPlayer;
        args.hours = aHours;
        void* callback{};
        const BSFixedString script(vampireScript);
        const BSFixedString function(apMethod);
        return vm->DispatchMethodCall(handle, script, function, &args, &callback);
    }

    bool ReadFields()
    {
        const auto* time = TimeData::Get();
        if (!object || !time || !time->GameDaysPassed)
            return false;
        day = time->GameDaysPassed->f;
        status = object->GetVariable("::VampireStatus_var");
        last = object->GetVariable("::LastFeedTime_var");
        timer = object->GetVariable("::FeedTimer_var");
        race = object->GetVariable("::CureRace_var");
        return std::isfinite(day) && status && status->type == BSScript::Variable::kInteger &&
               last && last->type == BSScript::Variable::kFloat && timer && timer->type == BSScript::Variable::kFloat &&
               race && (race->type == BSScript::Variable::kEmpty || race->type == BSScript::Variable::kObject ||
                        (race->type > BSScript::Variable::kMax && (race->type & 1) == 0));
    }

    float day{};
    BSScript::Variable *status{}, *last{}, *timer{}, *race{};
    BSScript::IVirtualMachine* vm{};
    BSScript::Object* object{};
    uint64_t handle{};
};

std::optional<VampireState> CaptureVampire(const PersonalChecks& aChecks, bool aExpected)
{
    Vampire quest;
    if (!quest.object && !aExpected)
        return VampireState{};
    if (!quest.ReadFields())
        return {};
    auto* race = quest.race->GetObject();
    const auto handle = race ? race->GetHandle() : 0;
    const auto id = BSScript::IsFormHandle(handle) ? BSScript::FormIdOfHandle(handle) : 0;
    return aChecks.hunger(quest.status->data.i, id, quest.day, quest.last->data.f);
}

bool ApplyVampire(const PersonalChecks& aChecks, const VampireState& aState)
{
    Vampire quest;
    if (!quest.object)
        return !aState.stage;
    if (!quest.ReadFields())
        return false;
    auto* race = aState.cureRace ? TESForm::GetById(aState.cureRace) : nullptr;
    if (aState.cureRace && (!race || race->IsDeleted() || race->formType != FormType::Race))
        return false;
    // No reset or replay of VampireChange. The selected base and learned spells are already installed.
    const auto clock = aChecks.feeding(aState, quest.day);
    quest.status->Set(static_cast<int32_t>(aState.stage));
    quest.last->Set(clock.last);
    quest.timer->Set(aState.days);
    if (race)
    {
        quest.race->SetForm(race, quest.vm);
        if (!quest.race->GetObject())
            return false;
    }
    else
        quest.race->Clear();
    // One registration per handle. Do not race two asynchronously dispatched unregister/register calls.
    return clock.interval > 0.f ? quest.Queue("RegisterForUpdateGameTime", false, clock.interval)
                                : quest.Queue("UnregisterForUpdateGameTime");
}

} // namespace

uint64_t SkippedBodyState()
{
    return s_skipped.load(std::memory_order_relaxed);
}

VampireState ReadVampire(const PersonalChecks& aChecks, bool aExpected)
{
    if (const auto state = CaptureVampire(aChecks, aExpected))
        return *state;
    SkipState("capture");
    return {};
}

void RestoreVampire(const PersonalChecks& aChecks, const VampireState& aState)
{
    if (!ApplyVampire(aChecks, aState))
        SkipState("restore");
}

std::vector<uint32_t> Dispatch::PersonalQuests(bool (*aMatch)(std::string_view)) const
{
    std::vector<uint32_t> result;
    if (const auto* data = ModManager::Get())
        for (const auto* quest : data->quests)
            if (quest && !quest->IsDeleted() && !quest->IsTemporary())
                if (const auto* id = quest->idName.AsAscii(); id && aMatch(id))
                    result.push_back(quest->formID);
    return result;
}

void Dispatch::ReopenCure()
{
    const auto calls = Active();
    if (!calls || calls->View()->local != calls->View()->host)
        return;
    const auto* game = GameVM::Get();
    auto* vm = game ? game->virtualMachine : nullptr;
    auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
    auto* form = TESForm::GetById(kCureQuest);
    if (!policy || !form || form->IsDeleted() || form->formType != FormType::Quest)
        return;
    auto* quest = static_cast<TESQuest*>(form);
    const auto* previous = quest->GetStage(200);
    if (!previous || !previous->IsDone() || quest->currentStage == 25)
        return;
    const auto handle = policy->GetHandleForObject(static_cast<uint32_t>(form->formType), form);
    if (!handle || handle == policy->EmptyHandle())
        return;
    void* callback{};
    BodyArguments args(*vm);
    args.stage = 25;
    const BSFixedString script("Quest"), method("SetCurrentStageID");
    if (!vm->DispatchMethodCall(handle, script, method, &args, &callback))
        spdlog::warn("Could not reopen the shared vampire cure quest");
}

bool Dispatch::Invoke(BodyAction aAction)
{
    if (!Active())
        return false;
    Vampire quest;
    bool sent{};
    switch (aAction)
    {
    case BodyAction::Feed: sent = quest.Queue("VampireFeed"); break;
    case BodyAction::Change: sent = quest.Queue("VampireChange", true); break;
    case BodyAction::Cure: sent = quest.Queue("VampireCure", true); break;
    default: return false;
    }
    if (!sent)
        spdlog::warn("Could not queue personal vampire action {}", static_cast<int>(aAction));
    return sent;
}
} // namespace Coop::Native

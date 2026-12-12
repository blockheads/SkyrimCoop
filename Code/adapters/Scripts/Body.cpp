#include <Forms/TESQuest.h>
#include <Misc/GameVM.h>
#include <PlayerCharacter.h>
#include <TES.h>
#include <adapters/Saves/Progress.h>
#include <adapters/Scripts/Dispatch.h>
#include <scripts/rules/Body.h>
#include <spdlog/spdlog.h>

namespace Coop::Native
{
namespace
{
struct BodyArguments final : BSScript::IFunctionArguments
{
    explicit BodyArguments(BSScript::IVirtualMachine& aVm) : vm(aVm) {}
    BSScript::IVirtualMachine& vm;
    bool player{};
    float hours{};

    bool Prepare(Statement* apArguments) const noexcept override
    {
        if (!apArguments->SetSize(player || hours > 0 ? 1U : 0U))
            return false;
        if (player)
        {
            apArguments->vars->SetActor(PlayerCharacter::Get(), &vm);
            return apArguments->vars->GetObject() != nullptr;
        }
        if (hours > 0)
            apArguments->vars->Set(hours);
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

    BSScript::IVirtualMachine* vm{};
    BSScript::Object* object{};
    uint64_t handle{};
};
} // namespace

std::vector<uint32_t> Dispatch::PersonalQuests() const
{
    std::vector<uint32_t> result;
    if (const auto* data = ModManager::Get())
        for (const auto* quest : data->quests)
            if (quest && !quest->IsDeleted() && !quest->IsTemporary())
                if (const auto* id = quest->idName.AsAscii(); id && BodyRecord(id))
                    result.push_back(quest->formID);
    return result;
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

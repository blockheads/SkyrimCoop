#include <Forms/TESQuest.h>
#include <Misc/GameVM.h>
#include <PlayerCharacter.h>
#include <TES.h>
#include <TimeManager.h>
#include <adapters/Saves/Personal.h>
#include <adapters/Scripts/Body.h>
#include <adapters/Scripts/Dispatch.h>
#include <atomic>
#include <bit>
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

// Keep only names from the VM's visitor. Acquire and release individual script objects outside its lock.
struct QuestScripts final : BSScript::IForEachScriptObjectFunctor
{
    explicit QuestScripts(uint32_t aQuest)
    {
        const auto* game = GameVM::Get();
        vm = game ? game->virtualMachine : nullptr;
        auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
        const auto* form = TESForm::GetById(aQuest);
        if (!policy || !form || form->formType != FormType::Quest || form->IsDeleted() || form->IsTemporary())
            return;
        handle = policy->GetHandleForObject(static_cast<uint32_t>(form->formType), form);
        if (handle && handle != policy->EmptyHandle())
            vm->ForEachBoundObject(handle, this);
    }

    uint32_t Visit(BSScript::Object* apObject, bool) override
    {
        if (apObject && apObject->pType && apObject->pType->linkedValid >= 2 && names.size() < 32)
            if (const auto* name = apObject->pType->name.AsAscii(); name && *name)
                names.emplace_back(name);
        return 1;
    }

    BSScript::IVirtualMachine* vm{};
    uint64_t handle{};
    std::vector<std::string> names;
};

struct BoundScript
{
    BoundScript(const QuestScripts& aQuest, const std::string& aName)
    {
        aQuest.vm->FindBoundObject(aQuest.handle, aName.c_str(), &object);
    }
    NO_COPY_MOVE(BoundScript);
    ~BoundScript()
    {
        if (object)
            object->DecRef();
    }

    template <class F> void Variables(F aVisit) const
    {
        if (!object || !object->pType)
            return;
        auto* slot = reinterpret_cast<BSScript::Variable*>(object + 1);
        const auto walk = [&](const auto& self, const BSScript::ObjectTypeInfo* type) -> void {
            if (type->pParent)
                self(self, type->pParent);
            const auto* info = type->data ? type->GetVariables() : nullptr;
            for (uint32_t i = 0; i < type->variableCount; ++i, ++slot)
                if (info && info[i].name.AsAscii())
                    aVisit(info[i], *slot);
        };
        walk(walk, object->pType);
    }

    BSScript::Object* object{};
};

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

bool ReferencesQuest(uint32_t aSource, uint32_t aTarget)
{
    const QuestScripts quest(aSource);
    for (const auto& name : quest.names)
    {
        const BoundScript script(quest, name);
        bool found{};
        script.Variables([&](const auto&, const BSScript::Variable& value) {
            if (auto* target = value.GetObject())
            {
                const auto handle = target->GetHandle();
                if (BSScript::IsFormHandle(handle) && BSScript::FormIdOfHandle(handle) == aTarget)
                    found = true;
            }
        });
        if (found)
            return true;
    }
    return false;
}

namespace
{
struct CallArguments final : BSScript::IFunctionArguments
{
    CallArguments(BSScript::IVirtualMachine& aVm, const BodyMethod& aMethod) : vm(aVm), method(aMethod) {}
    BSScript::IVirtualMachine& vm;
    const BodyMethod& method;

    bool Prepare(Statement* apArguments) const noexcept override
    {
        if (!apArguments->SetSize(static_cast<uint32_t>(method.arguments.size())))
            return false;
        for (size_t i = 0; i < method.arguments.size(); ++i)
        {
            const auto& arg = method.arguments[i];
            auto& value = apArguments->vars[i];
            switch (arg.kind)
            {
            case ArgumentKind::Player:
                if (!PlayerCharacter::Get())
                    return false;
                value.SetActor(PlayerCharacter::Get(), &vm);
                if (!value.GetObject())
                    return false;
                break;
            case ArgumentKind::Boolean: value.Set(arg.bits != 0); break;
            case ArgumentKind::Integer: value.Set(std::bit_cast<int32_t>(arg.bits)); break;
            case ArgumentKind::Float: value.Set(std::bit_cast<float>(arg.bits)); break;
            default: return false;
            }
        }
        return true;
    }
};

bool Matches(BSScript::IFunction& aFunction, const BodyMethod& aMethod)
{
    using Value = BSScript::Variable;
    if (aFunction.GetIsNative() || aFunction.GetIsStatic() || aFunction.GetIsEmpty() ||
        aFunction.GetFunctionType() != BSScript::FunctionType::kNormal ||
        aFunction.GetReturnType().type != Value::kEmpty || aFunction.GetParamCount() != aMethod.arguments.size() ||
        !aFunction.GetObjectTypeName().Is(aMethod.script) || !aFunction.GetName().Is(aMethod.name))
        return false;
    for (uint32_t i = 0; i < aMethod.arguments.size(); ++i)
    {
        BSFixedString name;
        Value::Type type{};
        aFunction.GetParam(i, name, type);
        switch (aMethod.arguments[i].kind)
        {
        case ArgumentKind::Player:
            if (type <= Value::kMax || (type & 1) != 0 ||
                !reinterpret_cast<const BSScript::ObjectTypeInfo*>(type)->name.Is("Actor"))
                return false;
            break;
        case ArgumentKind::Boolean: if (type != Value::kBoolean) return false; break;
        case ArgumentKind::Integer: if (type != Value::kInteger) return false; break;
        case ArgumentKind::Float: if (type != Value::kFloat) return false; break;
        default: return false;
        }
    }
    return true;
}
} // namespace

bool Dispatch::Invoke(const BodyMethod& aMethod)
{
    const auto calls = Active();
    if (!calls || !calls->BodyQuest(aMethod.quest) || calls->View()->local == calls->View()->host)
        return false;
    const QuestScripts quest(aMethod.quest);
    for (const auto& name : quest.names)
    {
        if (!SameName(name, aMethod.script))
            continue;
        const BoundScript script(quest, name);
        auto* type = script.object ? script.object->pType : nullptr;
        if (!type || !type->name.Is(name) || type->namedStateCount)
            return false;
        // Only a method the bound script itself declares. Never resolve an inherited native, event or
        // state override by a name from the packet. Dispatch using the installed function's own names.
        for (auto* member : type->GetMemberFunctions())
            if (member && Matches(*member, aMethod) && Active() == calls)
            {
                CallArguments args(*quest.vm, aMethod);
                void* callback{};
                return quest.vm->DispatchMethodCall(quest.handle, type->name, member->GetName(), &args, &callback);
            }
    }
    return false;
}
} // namespace Coop::Native

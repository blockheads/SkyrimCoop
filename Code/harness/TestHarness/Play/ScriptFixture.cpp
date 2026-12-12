#include <Forms/TESForm.h>
#include <Forms/TESRace.h>
#include <Functions/Misc.h>
#include <Misc/GameVM.h>
#include <Play/Inputs.h>
#include <Play/Online.h>
#include <Play/Runtime.h>
#include <Play/Storage.h>
#include <PlayerCharacter.h>
#include <TestHarness/Play/LocalPlay.h>
#include <TestHarness/Play/ScriptFixture.h>
#include <TestHarness/Play/ScriptVM.h>
#include <cmath>
#include <map>
#include <mutex>
#include <scripts/ScriptTypes.h>
#include <type_traits>
#include <vector>

namespace TestHarness::Scripts
{
Json Error(std::string_view aWhy)
{
    return {{"ok", false}, {"error", aWhy}};
}

uint32_t Id(const Json& aValue)
{
    if (!aValue.is_number_integer())
        return 0;
    const auto id = aValue.get<uint64_t>();
    return id <= UINT32_MAX ? static_cast<uint32_t>(id) : 0;
}

bool CanChange()
{
    if (!Coop::Runtime::Ready() || Coop::Runtime::Saves().ChangingWorld())
        return false;
    return Coop::Runtime::ActionInput() || (!Coop::LocalPlay::Active() && !Coop::Runtime::OnlineBusy());
}

namespace
{
bool Identifier(std::string_view aName)
{
    return !aName.empty() && aName.size() <= 128 && !aName.contains('\0');
}
} // namespace

Pin<Type> Class(Vm& aVm, const Json& aRequest)
{
    const auto name = aRequest.value("class", std::string{});
    if (!Identifier(name))
        return {};
    Type* type{};
    const bool found = aVm.GetScriptObjectType1(BSFixedString(name), &type);
    Pin<Type> result(type);
    if (!found || !result || result->linkedValid < 2 || !result->data)
        return {};
    return result;
}

Pin<BSScript::Object> Bound(Vm& aVm, uint32_t aId, const std::string& aName)
{
    const auto* form = aId ? TESForm::GetById(aId) : nullptr;
    auto* policy = aVm.GetObjectHandlePolicy();
    if (!policy || !form || form->IsDeleted() || !Identifier(aName))
        return {};
    const auto handle = policy->GetHandleForObject(static_cast<uint32_t>(form->formType), form);
    if (!handle || handle == policy->EmptyHandle() || !policy->IsHandleObjectAvailable(handle))
        return {};
    BSScript::Object* object{};
    const bool found = aVm.FindBoundObject(handle, aName.c_str(), &object);
    Pin<BSScript::Object> result(object);
    if (!found || !result || result->GetHandle() != handle)
        return {};
    return result;
}

std::optional<Value> Read(const Variable& aValue)
{
    switch (aValue.type)
    {
    case Variable::kEmpty: return Value{};
    case Variable::kBoolean: return aValue.data.b;
    case Variable::kInteger: return aValue.data.i;
    case Variable::kFloat:
        if (std::isfinite(aValue.data.f))
            return aValue.data.f;
        return {};
    case Variable::kString: return std::string(aValue.data.s ? aValue.data.s : "");
    default:
        if (aValue.type != Variable::kObject && (aValue.type <= Variable::kMax || (aValue.type & 1)))
            return {};
        if (auto* object = aValue.GetObject())
        {
            const auto handle = object->GetHandle();
            if (BSScript::IsFormHandle(handle))
                return Form{BSScript::FormIdOfHandle(handle)};
            return {};
        }
        return Value{};
    }
}

Json Encode(const Value& aValue)
{
    return std::visit([](const auto& item) -> Json {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, std::monostate>)
            return nullptr;
        else if constexpr (std::is_same_v<T, Form>)
            return {{"form", item.id}};
        else
            return item;
    }, aValue);
}

namespace
{
const Type::VariableInfo* Declaration(const Type& aType, std::string_view aField)
{
    if (aType.data)
        for (uint32_t i = 0; i < aType.variableCount; ++i)
            if (aType.GetVariables()[i].name.Is(aField))
                return &aType.GetVariables()[i];
    return nullptr;
}

bool PrepareFixture(Setup aSetup, Vm& aVm, const BSScript::Object& aObject, Variable& aSlot, uintptr_t aType,
                    const Json& aValue)
{
    if (aSetup == Setup::ReadOnly || !CanChange() || (aObject.lockedBy & ~uintptr_t{1}))
        return false;
    if (aSetup == Setup::PlayerRace)
    {
        auto* player = PlayerCharacter::Get();
        auto* race = player ? player->race : nullptr;
        if (!race || race->IsDeleted() || !aValue.is_object() || aValue.size() != 1 || !aValue.contains("form") ||
            race->formID != Id(aValue["form"]))
            return false;
        Variable packed;
        packed.SetForm(race, &aVm);
        auto* bound = packed.GetObject();
        const auto handle = bound ? bound->GetHandle() : 0;
        if (!BSScript::IsFormHandle(handle) || BSScript::FormIdOfHandle(handle) != race->formID ||
            packed.type != aType || (aObject.lockedBy & ~uintptr_t{1}))
            return false;
        ENGINE_FUNCTION(assign, 104297);
        assign(&aSlot, &packed);
        return true;
    }
    if (aSlot.type != aType || !aValue.is_number() || aValue != 0)
        return false;
    if (aSetup == Setup::ClearFlag && aSlot.type == Variable::kBoolean)
        aSlot.Set(false);
    else if (aSetup == Setup::ClearCount && aSlot.type == Variable::kInteger)
        aSlot.Set(int32_t{});
    else
        return false;
    return true;
}

Json Inspect(Vm& aVm, const Json& aRequest, bool aState)
{
    const auto id = Id(aRequest.value("object", Json(nullptr)));
    const auto script = aRequest.value("script", std::string{});
    const auto object = Bound(aVm, id, script);
    if (!object || !object->pType || object->pType->linkedValid < 2)
        return Error("No such bound script");
    if (aState)
    {
        if (aRequest.contains("state"))
            return Error("script_state is read only");
        const auto* state = object->currentState.AsAscii();
        return {{"ok", true}, {"state", state ? state : ""}};
    }
    const auto field = aRequest.value("var", std::string{});
    if (!Identifier(field) || !object->pType->name.Is(script))
        return Error("Expected a script variable name");
    auto name = field;
    auto* declared = Declaration(*object->pType, name);
    if (!declared)
    {
        name = "::" + field + "_var";
        declared = Declaration(*object->pType, name);
    }
    auto* slot = declared ? object->GetVariable(name.c_str()) : nullptr;
    if (!slot || !declared)
        return Error("No such variable or auto property");
    if ((object->lockedBy & ~uintptr_t{1}) &&
        (slot->type == Variable::kString || slot->type == Variable::kObject || slot->type > Variable::kMax))
        return Error("Script is busy");
    if (aRequest.contains("form"))
        return Error("Use value with a form object for fixture setup");
    if (aRequest.contains("value") &&
        !PrepareFixture(FixtureField(id, script, field), aVm, *object, *slot, declared->type, aRequest["value"]))
        return Error("Unsupported setup value or busy script");
    const auto value = Read(*slot);
    if (!value)
        return Error("Unsupported Papyrus variable type");
    const auto* form = std::get_if<Form>(&*value);
    const auto type = slot->type > Variable::kMax ? Variable::kObject : slot->type;
    return {{"ok", true}, {"name", name}, {"type", static_cast<uint32_t>(type)},
            {"value", form ? Json(form->id) : Encode(*value)}};
}

Json Stacks(Vm& aVm)
{
    struct Stack
    {
        uint32_t id, state, freeze;
        std::vector<std::string> frames;
        std::vector<uintptr_t> owners;
    };
    auto& vm = reinterpret_cast<BSScript::VirtualMachine&>(aVm);
    std::map<uintptr_t, uint32_t> ids;
    std::vector<Stack> rows;
    bool truncated{};
    {
        const std::unique_lock lock(vm.runningStacksLock, std::try_to_lock);
        if (!lock.owns_lock())
            return Error("VM stack table is busy");
        for (const auto& entry : vm.allRunningStacks)
        {
            const auto* stack = entry.value;
            if (!stack)
                continue;
            ids.emplace(reinterpret_cast<uintptr_t>(stack), entry.key);
            auto& row = rows.emplace_back(Stack{entry.key, stack->state, stack->freezeState, {}, {}});
            for (auto* frame = stack->pTop; frame; frame = frame->pPrevious)
            {
                if (row.frames.size() == 32)
                {
                    truncated = true;
                    break;
                }
                auto* function = frame->pFunction;
                const auto* script = function ? function->GetObjectTypeName().AsAscii() : nullptr;
                const auto* name = function ? function->GetName().AsAscii() : nullptr;
                row.frames.emplace_back(std::string(script ? script : "") + "." + (name ? name : ""));
                const auto* self = frame->self.GetObject();
                row.owners.push_back(self ? self->lockedBy & ~uintptr_t{1} : 0);
            }
        }
    }
    Json stacks = Json::array();
    for (const auto& row : rows)
    {
        std::vector<uint32_t> holders;
        for (const auto address : row.owners)
        {
            const auto it = ids.find(address);
            holders.push_back(it == ids.end() ? 0 : it->second);
        }
        stacks.push_back({{"id", row.id}, {"frames", row.frames}, {"holders", holders},
                          {"state", row.state}, {"freeze", row.freeze}});
    }
    return {{"ok", true}, {"stacks", std::move(stacks)}, {"truncated", truncated}};
}

Json Globals(Vm& aVm, const Json& aRequest)
{
    const auto type = Class(aVm, aRequest);
    if (!type)
        return Error("No such script class in the VM");
    Json natives = Json::object(), parameters = Json::object();
    for (auto* function : type->GetGlobalFunctions())
    {
        if (!function || !function->GetIsNative() || !function->GetIsStatic())
            continue;
        const auto* name = function->GetName().AsAscii();
        const auto* script = function->GetObjectTypeName().AsAscii();
        if (!name || !script)
            continue;
        const Coop::NativeKind kind(script, name);
        // The current dispatch identifies explicit player operations. It cannot prove indirect native reach.
        const bool player = kind.task == Coop::NativeTask::Player || kind.task == Coop::NativeTask::Training ||
                            kind.award != Coop::Award::None;
        natives[name] = player ? Json(true) : Json(nullptr);
        parameters[name] = function->GetParamCount();
    }
    return {{"ok", true}, {"natives", std::move(natives)}, {"parameters", std::move(parameters)},
            {"reach_complete", false}};
}
} // namespace
} // namespace TestHarness::Scripts

namespace TestHarness
{
std::optional<nlohmann::json> ScriptFixture(std::string_view aCommand, const nlohmann::json& aRequest)
{
    using namespace Scripts;
    if (aCommand != "papyrus_call" && aCommand != "papyrus_result" && aCommand != "engine_events" &&
        aCommand != "script_state" && aCommand != "script_var" && aCommand != "script_stacks" &&
        aCommand != "global_natives")
        return {};
    if (!aRequest.is_object() || (aRequest.contains("player_action") && !aRequest["player_action"].is_boolean()))
        return Error("Invalid script request");
    for (const auto* field : {"class", "function", "script", "var"})
        if (aRequest.contains(field) && !aRequest[field].is_string())
            return Error("Expected a script name");
    for (const auto* field : {"id", "since"})
        if (aRequest.contains(field) && (!aRequest[field].is_number_integer() || aRequest[field] < 0))
            return Error("Expected a nonnegative integer");
    if (aCommand == "papyrus_result")
        return Result(aRequest);
    if (aCommand == "engine_events")
        return Events(aRequest);
    auto* game = GameVM::Get();
    auto* vm = game ? game->virtualMachine : nullptr;
    if (!vm)
        return Error("The script VM is unavailable");
    if (aCommand == "papyrus_call")
        return Call(*vm, aRequest);
    if (aCommand == "script_stacks")
        return Stacks(*vm);
    if (aCommand == "global_natives")
        return Globals(*vm, aRequest);
    return Inspect(*vm, aRequest, aCommand == "script_state");
}

bool StopScriptFixture()
{
    if (!Scripts::CallsReleased())
        return false;
    Scripts::StopEvents();
    Scripts::ForgetCalls();
    return true;
}
} // namespace TestHarness

#include <Forms/TESForm.h>
#include <Functions/Misc.h>
#include <NoCopyMove.h>
#include <Play/Inputs.h>
#include <TestHarness/Play/ScriptVM.h>
#include <adapters/Quests/Story.h>
#include <atomic>
#include <cmath>
#include <game/GameInput.h>
#include <intrin.h>
#include <limits>
#include <memory>
#include <mutex>
#include <scripts/rules/Body.h>
#include <vector>

namespace TestHarness::Scripts
{
namespace
{
std::atomic_uint32_t s_live{};
std::mutex s_lock;
Replies s_results;

// Only the command thread changes the owner. A disconnect can replace the inbox without a load event.
void CheckWorld(const std::shared_ptr<Coop::GameInput>& aGame)
{
    static std::weak_ptr<Coop::GameInput> s_owner;
    if (!aGame)
    {
        // Travel can close input while this same VM is still running the latent stack.
        if (const auto paused = s_owner.lock(); paused && !paused->replaced.load())
            return;
    }
    if (s_owner.owner_before(aGame) || aGame.owner_before(s_owner))
    {
        ForgetCalls();
        s_owner = aGame;
    }
}

struct Returned final : BSScript::IStackCallbackFunctor
{
    NO_COPY_MOVE(Returned);
    explicit Returned(uint64_t aId) : id(aId)
    {
        refCount = 1;
        ++s_live;
    }

    void operator()(Variable aValue) override
    {
        auto value = Read(aValue);
        const std::lock_guard lock(s_lock);
        s_results.Complete(id, std::move(value));
    }

    ~Returned() override
    {
        // A stack can be discarded without a return. Keep the first answer if there was one.
        const std::lock_guard lock(s_lock);
        s_results.Complete(id, {});
        --s_live;
    }
    uint64_t id;
};

bool Pack(Vm& aVm, Variable& aOut, Variable::Type aType, const Json& aValue)
{
    if (aType == Variable::kBoolean && aValue.is_boolean())
        aOut.Set(aValue.get<bool>());
    else if (aType == Variable::kInteger && aValue.is_number_integer())
    {
        const auto number = aValue.get<double>();
        if (number < INT32_MIN || number > INT32_MAX)
            return false;
        aOut.Set(aValue.get<int32_t>());
    }
    else if (aType == Variable::kFloat && aValue.is_number())
    {
        const auto number = aValue.get<double>();
        if (!std::isfinite(number) || std::abs(number) > static_cast<double>(std::numeric_limits<float>::max()))
            return false;
        aOut.Set(static_cast<float>(number));
    }
    else if (aType == Variable::kString && aValue.is_string())
    {
        const auto& text = aValue.get_ref<const std::string&>();
        if (text.size() > 256 || text.contains('\0'))
            return false;
        aOut.Set(text.c_str());
    }
    else if (aType > Variable::kMax && !(aType & 1))
    {
        if (aValue.is_null())
            return true;
        if (!aValue.is_object() || aValue.size() != 1 || !aValue.contains("form"))
            return false;
        const auto id = Id(aValue["form"]);
        auto* form = id ? TESForm::GetById(id) : nullptr;
        if (!form || form->IsDeleted())
            return false;
        aOut.SetForm(form, &aVm);
        auto* object = aOut.GetObject();
        if (!object || !object->pType || !object->pType->IsA(reinterpret_cast<const Type*>(aType)))
            return false;
        const auto handle = object->GetHandle();
        if (!BSScript::IsFormHandle(handle) || BSScript::FormIdOfHandle(handle) != id)
            return false;
        // 105148 compares type words exactly, including Actor arguments declared as ObjectReference.
        aOut.type = aType;
    }
    else
        return false;
    return true;
}

struct Arguments final : BSScript::IFunctionArguments
{
    explicit Arguments(uint32_t aCount) : values(aCount) {}
    std::vector<Variable> values;

    bool Prepare(Statement* apOut) const noexcept override
    {
        if (!apOut || !apOut->SetSize(static_cast<uint32_t>(values.size())) || (!values.empty() && !apOut->vars))
            return false;
        ENGINE_FUNCTION(assign, 104297);
        for (size_t i = 0; i < values.size(); ++i)
            assign(&apOut->vars[i], &values[i]);
        return true;
    }
};

bool Dispatch(Vm& aVm, BSScript::IFunction& aFunction, uint64_t aHandle, Arguments& aArgs, uint64_t aId)
{
    auto* callback = new Returned(aId);
    void* raw = callback;
    const auto& type = aFunction.GetObjectTypeName();
    const auto& name = aFunction.GetName();
    const bool queued = aHandle ? aVm.DispatchMethodCall(aHandle, type, name, &aArgs, &raw)
                                : aVm.DispatchStaticCall(type, name, &aArgs, &raw);
    // Dispatch takes a smart pointer by reference. Drop only the reference Skyrim left us.
    auto* remaining = static_cast<BSScript::IStackCallbackFunctor*>(raw);
    if (remaining && _InterlockedDecrement(reinterpret_cast<volatile long*>(&remaining->refCount)) == 0)
        delete remaining;
    return queued;
}
} // namespace

Json Call(Vm& aVm, const Json& aRequest)
{
    if (!CanChange() || !aVm.GetObjectHandlePolicy() || !Listen())
        return Error("Script input is unavailable");
    const auto name = aRequest.value("function", std::string{});
    if (!Supported(aRequest.value("class", std::string{}), name))
        return Error("Unsupported script fixture call");
    const auto type = Class(aVm, aRequest);
    auto* function = type ? type->GetFunction(name.c_str()) : nullptr;
    const bool method = aRequest.contains("self");
    if (!function || function->GetIsStatic() == method || function->GetIsEmpty() ||
        function->GetFunctionType() != BSScript::FunctionType::kNormal)
        return Error("The VM has no matching function");
    const auto args = aRequest.value("args", Json::array());
    if (!args.is_array() || args.size() > 16 || args.size() != function->GetParamCount())
        return Error("Wrong number of Papyrus arguments");
    Arguments arguments(function->GetParamCount());
    for (uint32_t i = 0; i < args.size(); ++i)
    {
        BSFixedString parameter;
        Variable::Type expected{};
        function->GetParam(i, parameter, expected);
        if (!Pack(aVm, arguments.values[i], expected, args[i]))
            return Error("Papyrus argument does not match the installed signature");
    }
    Variable self;
    Pin<BSScript::Object> receiver;
    uint64_t handle{};
    if (method)
    {
        const auto id = Id(aRequest["self"]);
        const auto script = aRequest.at("class").get<std::string>();
        receiver = Bound(aVm, id, script);
        if (!receiver && function->GetIsNative())
        {
            // A plain actor may have no bound script yet. Bind only its real engine type.
            auto* form = id ? TESForm::GetById(id) : nullptr;
            if (form && !form->IsDeleted())
                self.SetForm(form, &aVm);
        }
        auto* object = receiver ? receiver.get() : self.GetObject();
        if (!object || !object->pType || !object->pType->IsA(type.get()))
            return Error("No matching bound method on this form");
        handle = object->GetHandle();
        if (!BSScript::IsFormHandle(handle) || BSScript::FormIdOfHandle(handle) != id)
            return Error("The receiver has expired");
    }

    // The normal query hook carries this game's own player across VM waits. A request cannot name a doer.
    const auto game = Coop::Runtime::ActionInput();
    const auto scripts = game ? game->ActiveScripts() : nullptr;
    std::optional<Coop::ScriptCause> local;
    if (aRequest.value("player_action", false) && scripts)
        local = Coop::LocalScript(*scripts->View(), {});
    if (!CanChange() || (game && !scripts))
        return Error("Script input closed");
    CheckWorld(game);
    uint64_t id{};
    {
        const std::lock_guard lock(s_lock);
        if (s_live < Replies::capacity)
            id = s_results.Reserve();
    }
    if (!id)
        return Error("Too many outstanding Papyrus calls");
    const Coop::Native::StoryScope scope(local ? &*local : nullptr);
    if (!Dispatch(aVm, *function, handle, arguments, id))
        return Error("The VM refused to queue the call");
    return {{"ok", true}, {"id", id}};
}

Json Result(const Json& aRequest)
{
    CheckWorld(Coop::Runtime::ActionInput());
    const auto id = aRequest.value("id", uint64_t{});
    std::optional<Answer> answer;
    {
        const std::lock_guard lock(s_lock);
        answer = s_results.Read(id);
    }
    if (!answer)
        return Error("Unknown or expired Papyrus call");
    if (answer->done && !answer->value)
        return Error("The VM released the call without a supported result");
    return {{"ok", true}, {"done", answer->done}, {"value", answer->value ? Encode(*answer->value) : Json(nullptr)}};
}

void ForgetCalls()
{
    const std::lock_guard lock(s_lock);
    s_results.Clear();
}

bool CallsReleased()
{
    return s_live.load() == 0;
}
} // namespace TestHarness::Scripts

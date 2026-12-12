#pragma once
#include <Misc/BSScript.h>
#include <TestHarness/Play/ScriptChecks.h>
#include <memory>
#include <nlohmann/json.hpp>

namespace TestHarness::Scripts
{
using Json = nlohmann::json;
using Vm = BSScript::IVirtualMachine;
using Variable = BSScript::Variable;
using Type = BSScript::ObjectTypeInfo;

struct Release
{
    template <class T> void operator()(T* apRef) const { apRef->DecRef(); }
};
template <class T> using Pin = std::unique_ptr<T, Release>;

[[nodiscard]] Json Error(std::string_view aWhy);
[[nodiscard]] uint32_t Id(const Json& aValue);
[[nodiscard]] Pin<Type> Class(Vm& aVm, const Json& aRequest);
[[nodiscard]] Pin<BSScript::Object> Bound(Vm& aVm, uint32_t aId, const std::string& aName);
[[nodiscard]] std::optional<Value> Read(const Variable& aValue);
[[nodiscard]] Json Encode(const Value& aValue);
[[nodiscard]] bool CanChange();
[[nodiscard]] Json Call(Vm& aVm, const Json& aRequest);
[[nodiscard]] Json Result(const Json& aRequest);
void ForgetCalls();
[[nodiscard]] bool CallsReleased();
[[nodiscard]] bool Listen();
[[nodiscard]] Json Events(const Json& aRequest);
void StopEvents();
} // namespace TestHarness::Scripts

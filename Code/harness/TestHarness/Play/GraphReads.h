#pragma once
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>
#include <vector>

struct BShkbAnimationGraph;
struct TESObjectREFR;

namespace TestHarness::Graphs
{
using Json = nlohmann::json;

inline Json Error(const char* apMessage)
{
    return {{"ok", false}, {"error", apMessage}};
}

Json Machines(TESObjectREFR& aRef, std::string_view aFilter);
Json Clips(const BShkbAnimationGraph& aGraph);
std::vector<std::string> States(const BShkbAnimationGraph& aGraph);

Json Trace(const Json& aRequest);
void PollTrace();
void StopTrace();
Json Stream(const Json& aRequest);
uint64_t GraphUpdate(uint32_t aForm);
void PollStream();
void StopStream();
} // namespace TestHarness::Graphs

#include <AI/AIProcess.h>
#include <Forms/TESBoundObject.h>
#include <Functions/Actor.h>
#include <Functions/References.h>
#include <Interface/CrosshairPickData.h>
#include <Misc/InventoryEntry.h>
#include <Misc/MiddleProcess.h>
#include <RTTI.h>
#include <TestHarness/Play/BodyReads.h>
#include <TestHarness/Play/GraphFixture.h>
#include <TestHarness/Play/GraphReads.h>
#include <Utils.h>
#include <adapters/Actors/Reference.h>
#include <chrono>

namespace TestHarness
{
namespace
{
using Graphs::Error;
using Graphs::Json;

Json Flags(TESObjectREFR& aRef, const Json& aRequest)
{
    const auto names = aRequest.value("names", std::vector<std::string>{});
    if (names.empty() || names.size() > 128)
        return Error("graph_bool requires 1 to 128 names");
    auto values = Json::object();
    auto missing = Json::array();
    for (const auto& text : names)
    {
        BSFixedString name(text.c_str());
        bool value{};
        if (!EngineVirtual(aRef.animationGraphHolder).GetVariableBool(&name, &value))
            missing.push_back(text);
        values[text] = value;
    }
    if (missing.size() == names.size() && !aRef.GraphManagerKey())
        return Error("no graph manager");
    return {{"ok", true}, {"values", std::move(values)}, {"missing", std::move(missing)}};
}

Json State(const TESObjectREFR& aRef)
{
    const auto start = std::chrono::steady_clock::now();
    std::string bytes;
    const bool saved = aRef.formType == Actor::Type ? aRef.SaveAnimationGraphState(bytes) : aRef.SaveGraphs(bytes);
    const auto micros = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start);
    if (!saved || bytes.empty())
        return Error("no graph state");
    constexpr std::string_view digits = "0123456789abcdef";
    std::string hex;
    hex.reserve(bytes.size() * 2);
    for (const auto byte : bytes)
    {
        const auto n = static_cast<uint8_t>(byte);
        hex += digits[n >> 4];
        hex += digits[n & 15];
    }
    return {{"ok", true}, {"state", std::move(hex)}, {"micros", micros.count()}};
}

Json KillMove(const Json& aRequest)
{
    auto* lead = Cast<Actor>(Bodies::Reference(aRequest.value("attacker", 0x14u)));
    auto* victim = Cast<Actor>(Bodies::Reference(aRequest.value("victim", 0u)));
    if (!lead || !victim || lead == victim || lead->IsStillLoading() || victim->IsStillLoading() ||
        !lead->currentProcess || !victim->currentProcess)
        return Error("kill_move_check requires two loaded actors");
    const Coop::Native::Reference attacker(lead->GetHandle().handle.iBits, lead, lead->formID);
    const Coop::Native::Reference target(victim->GetHandle().handle.iBits, victim, victim->formID);
    if (!attacker.Get() || !target.Get())
        return Error("kill move participant unavailable");
    ENGINE_FUNCTION(lethal, 38559);
    ENGINE_FUNCTION(reach, 38538);
    ENGINE_FUNCTION(pick, 47272);
    ENGINE_FUNCTION(gap, 47273);
    const auto distance = reach(lead);
    const auto* chosen = pick(lead, distance, nullptr);
    const auto picked = chosen ? chosen->formID : 0;
    const auto* crosshair = CrosshairPickData::Get();
    const auto* process = lead->currentProcess;
    const auto* middle = process ? process->middleProcess : nullptr;
    const auto* entry = middle ? middle->rightEquippedObject : nullptr;
    const auto* object = process ? process->equippedObject[1] : nullptr;
    return {{"ok", true},
            {"right_entry", entry && entry->pObject ? entry->pObject->formID : 0},
            {"right_object", object ? object->formID : 0},
            {"attack_target", picked},
            {"crosshair_actor", crosshair ? TESObjectREFR::ActorIdByHandle(crosshair->targetActorHandle) : 0},
            {"should_attack_kill", lethal(lead, victim)},
            {"killable", victim->CanBeKilledBy(lead)},
            {"engaging_in_combat", lead->EngagingInCombat()},
            {"in_kill_move", lead->IsInKillMove()},
            {"attack_reach", distance},
            {"victim_gap", gap(lead, victim, false, nullptr)}};
}
} // namespace

std::optional<nlohmann::json> GraphFixture(std::string_view aCommand, const nlohmann::json& aRequest)
{
    try
    {
        if (aCommand == "kill_move_check")
            return KillMove(aRequest);
        if (aCommand == "anim_trace")
            return Graphs::Trace(aRequest);
        if (aCommand == "graph_stream")
            return Graphs::Stream(aRequest);
        if (aCommand != "graph_bool" && aCommand != "graph_bools" && aCommand != "graph_state" &&
            aCommand != "graph_machines")
            return {};
        auto* ref = Bodies::Reference(aRequest.value("actor", 0x14u));
        if (!ref || ref->IsStillLoading())
            return Graphs::Error("graph holder unavailable");
        if (aCommand == "graph_state")
            return State(*ref);
        if (aCommand == "graph_machines")
            return Graphs::Machines(*ref, aRequest.value("name", std::string{}));
        return Flags(*ref, aRequest);
    }
    catch (const Json::exception& e)
    {
        return Graphs::Error(e.what());
    }
}

void PollGraphFixture()
{
    Graphs::PollStream();
    Graphs::PollTrace();
}

void StopGraphFixture()
{
    Graphs::StopTrace();
    Graphs::StopStream();
}
} // namespace TestHarness

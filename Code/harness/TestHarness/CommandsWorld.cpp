#include "TestHarness/HudMessages.h"
#include "TestHarness/GraphStreamCheck.h"
#include <map>
#include <mutex>
#include "TestHarness/Commands.h"
#include "TestHarness/EngineCalls.h"
#include "TestHarness/Harness.h"
#include "TestHarness/Status.h"
#include <Main.h>
#include <Sky/Sky.h>
#include <Forms/TESWeather.h>
#include <core/Counters.h>

#include <core/World.h>
#include <Diagnostics/LogRing.h>
#include <Diagnostics/EngineReads.h>
#include <core/FormIds.h>
#include <Forms/AlchemyItem.h>
#include <core/ItemIds.h>
#include <Papyrus/GuestScripts.h>
#include <ports/IActorBridge.h>
#include <ports/IFormBridge.h>

// Reading the world, and the player acting on its objects.
namespace TestHarness
{
namespace
{
// {"cmd": "counters", "reset": false}: the named counters (sync/core/Counters.h); reset zeroes them after reading.
nlohmann::json CountersCommand(Harness&, const nlohmann::json& acRequest)
{
    nlohmann::json counters = CounterStatus();
    if (acRequest.value("reset", false))
        Diagnostics::Counters::Reset();
    return {{"ok", true}, {"counters", counters}};
}

// {"cmd": "world_clock"}: the repro freeze's state: frozen, steps left, world updates counted (FrameStepper).
nlohmann::json WorldClock(Harness& aHarness, const nlohmann::json&)
{
    const auto& cStepper = aHarness.Stepper;
    return {{"ok", true}, {"frozen", cStepper.Frozen()}, {"steps_left", cStepper.StepsLeft()}, {"world_frames", cStepper.WorldFrames()}};
}

// {"cmd": "world_freeze", "frozen": true}: stops the world's update in this game (Main::freezeTime); false lets it run.
nlohmann::json WorldFreeze(Harness& aHarness, const nlohmann::json& acRequest)
{
    Main* pMain = Main::Get();
    if (!pMain)
        return Error("no Main");
    const bool cFrozen = acRequest.value("frozen", true);
    aHarness.Stepper.Freeze(cFrozen);
    pMain->freezeTime = cFrozen;
    return WorldClock(aHarness, acRequest);
}

// {"cmd": "step", "frames": n}: in a frozen world, lets n more world updates run, then freezes again.
nlohmann::json Step(Harness& aHarness, const nlohmann::json& acRequest)
{
    if (!aHarness.Stepper.Frozen())
        return Error("the world is not frozen (world_freeze first)");
    aHarness.Stepper.Step(acRequest.value("frames", 1u));
    return WorldClock(aHarness, acRequest);
}

// {"cmd": "path_request", "target": id}: whether the engine builds a path request from the player to it.
nlohmann::json PathRequest(Harness&, const nlohmann::json& acRequest)
{
    return {{"ok", true}, {"request", EngineCalls::PlayerPathRequest(acRequest.value("target", 0u), acRequest.value("speed", 0.5f))}};
}

// {"cmd": "path_probe", "target": id}: why the player's path there would be refused, nobody moved (both ends on the
// navmesh, the engine's search run at once; docs/re/systems/pathing.md).
nlohmann::json PathProbe(Harness&, const nlohmann::json& acRequest)
{
    const auto cProbe = EngineCalls::ProbePath(acRequest.value("from", 0x14u), acRequest.value("target", 0u));
    if (!cProbe.found)
        return Error("no such reference in a cell");
    auto hex = [](const std::vector<uint32_t>& acIds)
    {
        nlohmann::json ids = nlohmann::json::array();
        for (const uint32_t cId : acIds)
            ids.push_back(std::format("{:X}", cId));
        return ids;
    };
    auto end = [](const EngineCalls::PathEnd& acEnd)
    {
        return nlohmann::json{{"resolved", acEnd.resolved}, {"navmesh", std::format("{:X}", acEnd.navMesh)}, {"triangle", acEnd.triangle},
                              {"at", acEnd.at}, {"point", acEnd.point}, {"triangle_flags", acEnd.triangleFlags},
                              {"closed_door", std::format("{:X}", acEnd.closedDoor)}};
    };
    nlohmann::json obstacleRefs = nlohmann::json::array();
    for (const auto& cObstacle : cProbe.obstacleRefs)
        obstacleRefs.push_back({{"ref", std::format("{:X}", cObstacle.ref)}, {"base", std::format("{:X}", cObstacle.base)}, {"name", cObstacle.name}, {"kind", cObstacle.kind},
                                {"actor", cObstacle.actor}, {"on_navmesh", cObstacle.onNavmesh}, {"distance", cObstacle.distance}});
    nlohmann::json crossing = nullptr;
    if (cProbe.crossable)
        crossing = {{"route", cProbe.crossingRoute}, {"to", cProbe.crossingTo}, {"gap", cProbe.crossingGap}};
    return {{"ok", true},           {"obstacle_refs", obstacleRefs}, {"crossing", crossing}, {"built", cProbe.built},        {"incomplete", cProbe.incomplete}, {"virtual_nodes", cProbe.virtualNodes},
            {"nodes", cProbe.nodes}, {"path_length", std::lround(cProbe.pathLength)}, {"path", cProbe.path}, {"start", end(cProbe.start)}, {"goal", end(cProbe.goal)},
            {"same_navmesh", cProbe.sameNavmesh}, {"linked", cProbe.linked}, {"hops", cProbe.hops}, {"way_length", std::lround(cProbe.wayLength)}, {"way", cProbe.way},
            {"closed_doors_on_way", cProbe.closedDoorsOnWay}, {"ledges_on_way", cProbe.ledgesOnWay},
            {"portals_on_way", cProbe.portalsOnWay}, {"goal_piece", cProbe.goalPiece}, {"goal_piece_exits", cProbe.goalPieceExits},
            {"obstacles", cProbe.obstacles}, {"start_doors", hex(cProbe.startDoors)}, {"goal_doors", hex(cProbe.goalDoors)},
            {"closed_doors", hex(cProbe.closedDoors)}};
}

// The native combat group's candidate set, separate from the current selected target.
nlohmann::json ReadCombat(Harness&, const nlohmann::json& acRequest)
{
    const auto cRead = EngineCalls::ReadCombat(acRequest.value("actor", 0u));
    if (!cRead) return Error("no such actor");
    nlohmann::json candidates = nlohmann::json::array();
    for (const auto& cCandidate : cRead->Candidates)
        candidates.push_back({{"actor", cCandidate.FormId}, {"detection", cCandidate.Detection},
                              {"attackers", cCandidate.Attackers}, {"flags", cCandidate.Flags}, {"stealth", cCandidate.Stealth},
                              {"line_of_sight", cCandidate.LineOfSight}, {"clear_path", cCandidate.ClearPath}, {"invisible", cCandidate.Invisible}, {"sneaking", cCandidate.Sneaking}, {"light", cCandidate.Light}, {"raw_light", cCandidate.RawLight}});
    return {{"ok", true}, {"controller_target", cRead->ControllerTarget}, {"actor_target", cRead->ActorTarget},
            {"papyrus_target", cRead->PapyrusTarget}, {"combat_state", cRead->State}, {"candidates", candidates},
            {"behavior", cRead->Behavior}, {"fleeing", cRead->Fleeing}, {"detected", cRead->Detected}, {"target_lost", cRead->TargetLost},
            {"inactive", cRead->Inactive}, {"ignoring", cRead->Ignoring}, {"stopped", cRead->Stopped},
            {"low_movement_delta", cRead->LowMovementDelta}, {"unreachable", cRead->Unreachable}, {"areas", cRead->Areas},
            {"target_position", cRead->TargetPosition}, {"target_predicted", cRead->TargetPredicted},
            {"close_range", cRead->CloseRange}, {"margin", cRead->Margin}, {"margin_max", cRead->MarginMax},
            {"reach", cRead->Reach}, {"target_reach", cRead->TargetReach}, {"since_attacked", cRead->SinceAttacked}, {"target_path_state", cRead->TargetPathState}, {"target_path_points", cRead->TargetPathPoints}};
}
// {"cmd": "sight", "actor": detector, "target": id}: the detector's line of sight to the target (stealth.md, "Line of
// sight"): CalculateLOS and CalculateDetection's verdicts, and a probe ray (37770) to each point with what it meets.
nlohmann::json ReadSight(Harness&, const nlohmann::json& acRequest)
{
    const auto cRead = EngineCalls::ReadSight(acRequest.value("actor", 0u), acRequest.value("target", 0x14u));
    if (!cRead)
        return Error("no such actors, or no process");
    nlohmann::json rays = nlohmann::json::array();
    for (const auto& cRay : cRead->Rays)
        rays.push_back({{"location", cRay.Location}, {"to", cRay.To}, {"hit", cRay.Hit}, {"hit_at", cRay.HitAt},
                        {"hit_ref", std::format("{:X}", cRay.HitReference)}, {"hit_node", cRay.HitNode},
                        {"cast_layer", cRay.CastLayer}, {"cast_ref", std::format("{:X}", cRay.CastReference)}, {"sees", cRay.Sees}});
    return {{"ok", true}, {"combat_target", std::format("{:X}", cRead->CombatTarget)}, {"angle", cRead->Angle},
            {"half_cone", cRead->HalfCone}, {"distance", cRead->Distance}, {"los", cRead->Los}, {"level", cRead->Level},
            {"in_view", cRead->InView}, {"line_of_sight", cRead->LineOfSight}, {"sound", cRead->Sound},
            {"sight", cRead->Sight}, {"sneak", cRead->Sneak}, {"target_noise", cRead->TargetNoise},
            {"target_noise_timer", cRead->TargetNoiseTimer}, {"rays", rays}};
}

// {"cmd": "status"}: the status (Status.h).
nlohmann::json GetStatus(Harness& aHarness, const nlohmann::json&)
{
    return {{"ok", true}, {"status", BuildStatus(aHarness)}};
}

// {"cmd": "actor_pools", "actor": id}: the pools' independent native value modifiers.
nlohmann::json ActorPoolsCommand(Harness&, const nlohmann::json& acRequest)
{
    auto pools = nlohmann::json::array();
    for (const auto& cPool : EngineCalls::ReadActorPools(acRequest.value("actor", 0x14u)))
        pools.push_back({{"index", cPool.Index}, {"base", cPool.Base}, {"permanent", cPool.Permanent},
                         {"temporary", cPool.Temporary}, {"damage", cPool.Damage}, {"current", cPool.Current}});
    return {{"ok", true}, {"pools", pools}};
}

// {"cmd": "factions", "actor": id}: its factions as the engine reads them (EngineCalls::ReadFactions).
nlohmann::json FactionsCommand(Harness&, const nlohmann::json& acRequest)
{
    auto factions = nlohmann::json::array();
    for (const auto& cFaction : EngineCalls::ReadFactions(acRequest.value("actor", 0x14u)))
        factions.push_back({{"faction", cFaction.Faction}, {"rank", cFaction.Rank}, {"reference", cFaction.Reference}});
    return {{"ok", true}, {"factions", factions}};
}

// {"cmd": "npc_templates", "actor": id}: this reference's leveled choices and NPC template chain.
nlohmann::json NpcTemplatesCommand(Harness&, const nlohmann::json& acRequest)
{
    const auto cTemplates = EngineCalls::ReadNpcTemplates(acRequest.value("actor", 0x14u));
    auto forms = nlohmann::json::array();
    for (const auto& cForm : cTemplates.Forms)
        forms.push_back({{"id", cForm.Id}, {"type", cForm.Type}, {"name", cForm.Name}, {"face", cForm.Face}, {"template", cForm.Template}});
    return {{"ok", true}, {"original", cTemplates.Original}, {"selected", cTemplates.Selected}, {"forms", forms}};
}

// {"cmd": "graph_bool", "actor": id, "names": ["IsAttackReady", ...]}: the actor's behavior graph
// booleans by name (false for one its graph lacks).
nlohmann::json GraphBool(Harness&, const nlohmann::json& acRequest)
{
    auto values = nlohmann::json::object();
    for (const auto& cName : acRequest.value("names", std::vector<std::string>{}))
        values[cName] = EngineCalls::GetGraphBool(acRequest.value("actor", 0x14u), cName.c_str());
    return {{"ok", true}, {"values", values}};
}

// {"cmd": "kill_move_check", "attacker": id, "victim": id}: what decides a kill move (EngineCalls::CheckKillMove).
nlohmann::json KillMoveCheckCommand(Harness&, const nlohmann::json& acRequest)
{
    const auto cCheck = EngineCalls::CheckKillMove(acRequest.value("attacker", 0x14u), acRequest.value("victim", 0u));
    return {{"ok", true},
            {"should_attack_kill", cCheck.ShouldAttackKill},
            {"killable", cCheck.Killable},
            {"engaging_in_combat", cCheck.EngagingInCombat},
            {"in_kill_move", cCheck.InKillMove},
            {"crosshair_actor", cCheck.CrosshairActor},
            {"attack_target", cCheck.AttackTarget},
            {"attack_reach", cCheck.AttackReach},
            {"victim_gap", cCheck.VictimGap},
            {"right_entry", cCheck.RightEntry},
            {"right_object", cCheck.RightObject}};
}

// {"cmd": "idle_conditions", "idle": id, "subject": id, "target": id}: the idle and its parents with their
// events and whether each one's list holds (EngineCalls::CheckIdleTree), and each condition evaluated alone
// (EngineCalls::CheckIdleConditions).
nlohmann::json IdleConditions(Harness&, const nlohmann::json& acRequest)
{
    auto idles = nlohmann::json::array();
    for (const auto& cNode : EngineCalls::CheckIdleTree(acRequest.value("idle", 0u), acRequest.value("subject", 0x14u),
                                                        acRequest.value("target", 0u)))
        idles.push_back({{"idle", cNode.Idle}, {"event", cNode.Event}, {"passes", cNode.Passes}});
    auto conditions = nlohmann::json::array();
    for (const auto& cCondition : EngineCalls::CheckIdleConditions(
             acRequest.value("idle", 0u), acRequest.value("subject", 0x14u), acRequest.value("target", 0u)))
        conditions.push_back({{"idle", cCondition.Idle},
                              {"function", cCondition.Function},
                              {"op", cCondition.OpCode},
                              {"or", cCondition.Or},
                              {"run_on", cCondition.RunOn},
                              {"comparison", cCondition.Comparison},
                              {"true", cCondition.True}});
    return {{"ok", true}, {"idles", idles}, {"conditions", conditions}};
}

// {"cmd": "anim_trace", "actors": [id, ...], "bools": ["bIsSynced", ...], "ints": [...]}: starts recording these actors'
// animations (AnimationTrace), or adds them; {"cmd": "anim_trace"} alone takes what was recorded so far, and
// {"cmd": "anim_trace", "stop": true} stops and takes the rest.
// {"cmd": "body_trace", "refs": [id, ...]}: starts recording these references' physics each frame (BodyTrace), or
// adds them; {"cmd": "body_trace"} alone takes what was recorded so far, {"cmd": "body_trace", "stop": true} the rest.
nlohmann::json BodyTraceCommand(Harness& aHarness, const nlohmann::json& acRequest)
{
    if (acRequest.value("stop", false))
        return {{"ok", true}, {"entries", aHarness.Bodies.Stop()}};
    if (acRequest.contains("refs"))
        aHarness.Bodies.Watch(acRequest.value("refs", std::set<uint32_t>{}));
    return {{"ok", true}, {"entries", aHarness.Bodies.Take()}};
}

// {"cmd": "gait", "seconds": 2}: each loaded humanoid's travel and its feet's motion against its body (GaitWatch).
nlohmann::json Gait(Harness& aHarness, const nlohmann::json& acRequest)
{
    return {{"ok", true}, {"actors", aHarness.Gait.Read(acRequest.value("seconds", 2.0))}};
}

// {"cmd": "jitter", "start": true}, then {"cmd": "jitter"}, {"stop": true}: what turned back on itself frame by frame.
nlohmann::json Jitter(Harness& aHarness, const nlohmann::json& acRequest)
{
    if (acRequest.value("start", false))
        aHarness.Jitter.Start();
    nlohmann::json reply = aHarness.Jitter.Read();
    reply["ok"] = true;
    if (acRequest.value("stop", false))
        aHarness.Jitter.Stop();
    return reply;
}

nlohmann::json AnimTrace(Harness& aHarness, const nlohmann::json& acRequest)
{
    if (acRequest.value("stop", false))
        return {{"ok", true}, {"entries", aHarness.Trace.Stop()}};
    if (acRequest.contains("actors"))
        aHarness.Trace.Watch(acRequest.value("actors", std::vector<uint32_t>{}), acRequest.value("bools", std::vector<std::string>{}),
                             acRequest.value("floats", std::vector<std::string>{}), acRequest.value("ints", std::vector<std::string>{}));
    return {{"ok", true}, {"entries", aHarness.Trace.Take()}};
}

std::string ToHex(const std::string& acBytes)
{
    static constexpr char cDigits[] = "0123456789abcdef";
    std::string hex(acBytes.size() * 2, '0');
    for (size_t i = 0; i < acBytes.size(); ++i)
    {
        hex[2 * i] = cDigits[uint8_t(acBytes[i]) >> 4];
        hex[2 * i + 1] = cDigits[uint8_t(acBytes[i]) & 0xF];
    }
    return hex;
}

std::string FromHex(const std::string& acHex)
{
    std::string bytes(acHex.size() / 2, '\0');
    for (size_t i = 0; i < bytes.size(); ++i)
        bytes[i] = char(std::stoi(acHex.substr(2 * i, 2), nullptr, 16));
    return bytes;
}

// {"cmd": "graph_state", "actor": id}: an actor or object's graph state, hex, and the save's microseconds.
nlohmann::json GraphState(Harness&, const nlohmann::json& acRequest)
{
    int64_t micros = 0;
    const std::string cState = EngineCalls::SaveGraphState(acRequest.value("actor", 0x14u), micros);
    if (cState.empty())
        return Error("no graph state");
    return {{"ok", true}, {"state", ToHex(cState)}, {"micros", micros}};
}

// {"cmd": "graph_machines", "actor": id, "name": "Standing"}: the actor's state machine clones whose name holds `name`,
// active or not, with the state each holds and the one its next activation enters.
nlohmann::json GraphMachines(Harness&, const nlohmann::json& acRequest)
{
    nlohmann::json machines = nlohmann::json::array();
    for (const auto& cMachine : EngineCalls::GetGraphMachines(acRequest.value("actor", 0u), acRequest.value("name", std::string{})))
        machines.push_back({{"behaviour", cMachine.Behaviour}, {"name", cMachine.Name}, {"active", cMachine.Active},
                            {"state", cMachine.State}, {"start_override", cMachine.StartOverride},
                            {"clone", std::format("{:X}", cMachine.Clone)}, {"template_active", cMachine.TemplateActive},
                            {"template_state", cMachine.TemplateState}, {"template_start", cMachine.TemplateStart}});
    return {{"ok", true}, {"machines", machines}};
}

// {"cmd": "graph_expressions", "actor": id}: the actor's expression modifier clones; "uncompiled" counts clones with
// expressions and no compiled set, enabled or not (an enabled one faults on its next update, 60025 +0x18).
nlohmann::json GraphExpressions(Harness&, const nlohmann::json& acRequest)
{
    const auto cModifiers = EngineCalls::GetGraphExpressionModifiers(acRequest.value("actor", 0x14u));
    if (!cModifiers)
        return Error("no such actor or no graph manager");
    nlohmann::json modifiers = nlohmann::json::array();
    int uncompiled = 0;
    for (const auto& cModifier : *cModifiers)
    {
        if (cModifier.Expressions > 0 && !cModifier.CloneCompiled)
            ++uncompiled;
        modifiers.push_back({{"graph", cModifier.Graph}, {"behaviour", cModifier.Behaviour}, {"name", cModifier.Name},
                             {"expressions", cModifier.Expressions}, {"enabled", cModifier.Enabled},
                             {"compiled", cModifier.CloneCompiled}, {"template_compiled", cModifier.TemplateCompiled},
                             {"clone", std::format("{:X}", cModifier.Clone)}});
    }
    return {{"ok", true}, {"uncompiled", uncompiled}, {"modifiers", modifiers}};
}

// {"cmd": "graph_stream", ...}: the graph input stream's live check (GraphStreamCheck.h).
nlohmann::json GraphStreamCommand(Harness&, const nlohmann::json& acRequest)
{
    return GraphStreamCheck::Command(acRequest);
}

// {"cmd": "load_graph_state", "actor": id, "state": hex}: loads it into the actor or object now.
nlohmann::json LoadGraphState(Harness&, const nlohmann::json& acRequest)
{
    int64_t micros = 0;
    const bool cLoaded = EngineCalls::LoadGraphState(acRequest.value("actor", 0u), FromHex(acRequest.value("state", std::string{})), micros);
    return {{"ok", cLoaded}, {"micros", micros}};
}

// {"cmd": "form_save", "form": id, "flags": n, "base": false}: what the form (with "base", the reference's base
// form) would write to a save for those change flags (default: its recorded changes), hex (FormState::Save).
nlohmann::json FormSave(Harness&, const nlohmann::json& acRequest)
{
    const std::optional<uint32_t> cFlags =
        acRequest.contains("flags") ? std::optional<uint32_t>(acRequest["flags"].get<uint32_t>()) : std::nullopt;
    const auto cSaved = EngineCalls::SaveFormState(acRequest.value("form", 0u), acRequest.value("base", false), cFlags);
    if (!cSaved)
        return Error("no such form, or a save or load runs");
    return {{"ok", true}, {"form", cSaved->FormId}, {"flags", cSaved->ChangeFlags}, {"data", ToHex(cSaved->Data)}};
}

// {"cmd": "form_load", "form": id, "flags": n, "data": hex}: loads it into the form now (FormState::Load).
nlohmann::json FormLoad(Harness&, const nlohmann::json& acRequest)
{
    if (!EngineCalls::LoadFormState(acRequest.value("form", 0u), acRequest.value("flags", 0u),
                                    FromHex(acRequest.value("data", std::string{}))))
        return Error("no such form, or a save or load runs");
    spdlog::info("Form state loaded (rpc): {:X}", acRequest.value("form", 0u));
    return Ok();
}

// {"cmd": "engine_events", "since": n}: the engine's script events numbered n and later (EngineEvents).
nlohmann::json GetEngineEvents(Harness& aHarness, const nlohmann::json& acRequest)
{
    return aHarness.Events.Since(acRequest.value("since", uint64_t(0)));
}

// {"cmd": "log_trail", "since": n}: the plugin's log lines (info and up) numbered n and later (Diagnostics::LogRing).
nlohmann::json GetLogTrail(Harness&, const nlohmann::json& acRequest)
{
    const auto& cRing = Diagnostics::PluginLog();
    const uint64_t cNext = cRing.Next();
    auto lines = nlohmann::json::array();
    for (const auto& cLine : cRing.Since(acRequest.value("since", uint64_t(0))))
        lines.push_back({{"seq", cLine.Seq}, {"time_ms", cLine.TimeMs}, {"level", cLine.Level}, {"text", cLine.Text}});
    return {{"ok", true}, {"lines", lines}, {"next", cNext}};
}

// {"cmd": "graph_writers", "actor": id}: the variables the actor's graphs write themselves, by node.
nlohmann::json GraphWriters(Harness&, const nlohmann::json& acRequest)
{
    auto writers = nlohmann::json::array();
    for (const auto& cWriter : EngineCalls::GetGraphWriters(acRequest.value("actor", 0x14u)))
        writers.push_back({{"project", cWriter.Project}, {"variable", cWriter.Variable}, {"project_name", cWriter.ProjectName},
                           {"behaviour", cWriter.Behaviour}, {"node", cWriter.Node}, {"index", cWriter.Index}});
    return {{"ok", true}, {"writers", writers}};
}

// {"cmd": "objects"}: the doors, containers, furniture and activators in the player's cell (state, lock, load door,
// position, base; lever: a lever furniture).
nlohmann::json Objects(Harness&, const nlohmann::json&)
{
    constexpr uint8_t cDoor = 29;      // FormType::Door
    constexpr uint8_t cFurniture = 40; // FormType::Furniture
    constexpr uint8_t cContainer = 28; // FormType::Container
    auto& forms = World::Get().GetFormBridge();
    auto objects = nlohmann::json::array();
    for (const auto& cObject : EngineCalls::GetCellObjects())
    {
        const uint32_t cId = cObject.Id;
        const bool cIsDoor = forms.IsObjectBaseFormType(cId, cDoor);
        const bool cHasLock = forms.ObjectHasLock(cId);
        // open_state: TESObjectREFR::OpenState, 1 open, 2 opening, 3 closed, 4 closing.
        objects.push_back(
            {{"id", cId},
             {"base", cObject.Base},
             {"activator", cObject.Activator},
             {"lever", cObject.ActivatorFurniture},
             {"door", cIsDoor},
             {"furniture", forms.IsObjectBaseFormType(cId, cFurniture)},
             {"container", forms.IsObjectBaseFormType(cId, cContainer)},
             {"name", forms.GetFormName(cId)},
             {"load_door", forms.IsLoadDoor(cId)},
             {"position", {cObject.Position[0], cObject.Position[1], cObject.Position[2]}},
             {"open_state", cIsDoor ? forms.GetObjectOpenState(cId) : 0},
             {"has_lock", cHasLock},
             {"locked", cHasLock && forms.ObjectIsLocked(cId)},
             {"lock_level", cHasLock ? forms.GetObjectLockLevel(cId) : 0}});
    }
    return {{"ok", true}, {"objects", objects}};
}

// {"cmd": "world_state", "ids"?: [id, ...], "details"?: true, "scripts"?: [class, ...]}: the loaded cells' references as
// this game shows them, details adding pose, physics, graph, effects, scripts the classes each one's bound scripts are
// or extend (GetLoadedReferences); defaults left out, JSON built off the game thread.
nlohmann::json WorldStateReply(const std::vector<EngineCalls::ReferenceState>& acRefs)
{
    auto references = nlohmann::json::array();
    for (const auto& cRef : acRefs)
    {
        nlohmann::json ref = {{"id", cRef.Id},
                              {"base", cRef.Base},
                              {"type", cRef.BaseType},
                              {"cell", cRef.Cell},
                              {"flags", cRef.Flags},
                              {"position", {cRef.Position[0], cRef.Position[1], cRef.Position[2]}},
                              {"rotation", {cRef.Rotation[0], cRef.Rotation[1], cRef.Rotation[2]}},
                              {"scale", cRef.Scale},
                              {"has_3d", cRef.Has3D}};
        if (cRef.Actor)
            ref["actor"] = true;
        if (cRef.Has3D)
        {
            ref["hidden"] = cRef.Hidden;
            ref["position_3d"] = {cRef.Position3D[0], cRef.Position3D[1], cRef.Position3D[2]};
            ref["branch"] = {{"name", cRef.Branch}, {"index", cRef.BranchIndex}};
            ref["flags_3d"] = cRef.Flags3D;
        }
        if (cRef.HasLock)
            ref["lock"] = {{"locked", cRef.Locked}, {"level", cRef.LockLevel}};
        if (cRef.OpenState)
            ref["open_state"] = cRef.OpenState;
        if (cRef.Owner)
            ref["owner"] = cRef.Owner;
        if (cRef.Changes)
            ref["changes"] = cRef.Changes;
        if (cRef.Leveled)
            ref["leveled"] = cRef.Leveled;
        if (cRef.Stored)
            ref["stored"] = true;
        if (cRef.OnPath)
            ref["on_path"] = true;
        if (!cRef.Scripts.empty())
            ref["scripts"] = cRef.Scripts;
        if (cRef.Items)
        {
            auto items = nlohmann::json::object();
            for (const auto& [cItem, cCount] : *cRef.Items)
                if (cCount)
                    items[std::format("{:X}", cItem)] = cCount;
            ref["items"] = items;
        }
        if (!cRef.Pose.empty())
        {
            auto pose = nlohmann::json::object();
            for (const auto& cNode : cRef.Pose)
            {
                // A name met again gets its number: "Door", "Door#2".
                std::string key = cNode.Name;
                for (int n = 2; pose.contains(key); ++n)
                    key = std::format("{}#{}", cNode.Name, n);
                pose[key] = {{"position", cNode.Position}, {"rotate", cNode.Rotate},
                             {"local_position", cNode.LocalPosition}, {"local_rotate", cNode.LocalRotate}};
            }
            ref["pose"] = pose;
        }
        if (!cRef.Collision.empty())
        {
            auto bodies = nlohmann::json::array();
            for (const auto& cBody : cRef.Collision)
                bodies.push_back({{"node", cBody.Node}, {"in_world", cBody.InWorld}, {"position", cBody.Position}, {"motion", cBody.Motion},
                                  {"awake", cBody.Awake}, {"rotation", cBody.Rotation}, {"velocity", cBody.Velocity},
                                  {"flags", cBody.Flags}, {"offset", cBody.Offset}, {"layer", cBody.Layer}});
            ref["collision"] = bodies;
        }
        if (!cRef.Graph.empty())
        {
            auto graph = nlohmann::json::object();
            for (const auto& [cName, cValue] : cRef.Graph)
                graph[cName] = cValue;
            ref["graph"] = graph;
        }
        if (!cRef.Effects.empty())
            ref["effects"] = cRef.Effects;
        references.push_back(std::move(ref));
    }
    return {{"ok", true}, {"references", references}};
}

std::function<nlohmann::json()> WorldState(Harness&, const nlohmann::json& acRequest)
{
    const auto cIds = acRequest.value("ids", std::vector<uint32_t>{});
    auto refs = EngineCalls::GetLoadedReferences(acRequest.value("details", false), acRequest.value("scripts", std::vector<std::string>{}));
    if (!cIds.empty())
        std::erase_if(refs, [&cIds](const auto& acRef) { return std::ranges::find(cIds, acRef.Id) == cIds.end(); });
    return [refs = std::move(refs)] { return WorldStateReply(refs); };
}

// {"cmd": "quest", "quest": id}: the quest's live state (EngineCalls::GetQuestState), to check what a save holds.
nlohmann::json Quest(Harness&, const nlohmann::json& acRequest)
{
    const auto cState = EngineCalls::GetQuestState(acRequest.value("quest", 0u));
    if (!cState)
        return Error("no such quest");
    auto aliases = nlohmann::json::array();
    for (const auto& cAlias : cState->Aliases)
        aliases.push_back({{"id", cAlias.Id}, {"name", cAlias.Name}, {"ref", cAlias.Ref}, {"fill_type", cAlias.FillType}, {"base", cAlias.Base}, {"location", cAlias.Location}});
    return {{"ok", true},
            {"flags", cState->Flags},
            {"current_stage", cState->CurrentStage},
            {"already_run", cState->AlreadyRun},
            {"start_event", cState->StartEvent},
            {"stages", cState->Stages},
            {"objectives", cState->Objectives},
            {"aliases", aliases}};
}

// {"cmd": "quest_allow_rerun", "quest": id}: a run-once quest a scenario started can start again (alreadyRun cleared).
nlohmann::json QuestAllowRerun(Harness&, const nlohmann::json& acRequest)
{
    if (!EngineCalls::AllowQuestRerun(acRequest.value("quest", 0u)))
        return Error("no such quest");
    return {{"ok", true}};
}

// {"cmd": "quest_force_alias", "quest", "alias", "ref", "parent", "x", "y"}: a scenario's fill of a reference alias, the
// reference read from its plugin as a quest's own fill reads one (a reference in a cell no game loaded).
nlohmann::json QuestForceAlias(Harness&, const nlohmann::json& acRequest)
{
    if (!EngineCalls::ForceQuestAlias(acRequest.value("quest", 0u), acRequest.value("alias", 0u), acRequest.value("ref", 0u),
                                      acRequest.value("parent", 0u), static_cast<int16_t>(acRequest.value("x", 0)),
                                      static_cast<int16_t>(acRequest.value("y", 0))))
        return Error("no such quest alias, or the reference could not be loaded");
    return {{"ok", true}};
}

// {"cmd": "demote_reference", "ref", "owner"}: the owner (a quest) lets its promoted reference go now; in an unloaded
// cell the reference is stored and collected, its aliases kept in its stored changes.
nlohmann::json DemoteReferenceCommand(Harness&, const nlohmann::json& acRequest)
{
    const auto cLetGo = EngineCalls::DemoteReference(acRequest.value("ref", 0u), acRequest.value("owner", 0u));
    if (!cLetGo)
        return Error("no such reference or owner");
    // 15331's result: false while another owner still holds it.
    return {{"ok", true}, {"let_go", *cLetGo}};
}

// {"cmd": "global", "global": id}: a global variable's value.
nlohmann::json Global(Harness&, const nlohmann::json& acRequest)
{
    const auto cValue = EngineCalls::GetGlobalValue(acRequest.value("global", 0u));
    if (!cValue)
        return Error("no such global");
    return {{"ok", true}, {"value", *cValue}};
}

// {"cmd": "script_state", "object": id, "script": name, "state"?: name}: the state that script on the object is
// in, put in that state first when one is given.
nlohmann::json ScriptState(Harness&, const nlohmann::json& acRequest)
{
    if (acRequest.contains("state") && !EngineCalls::SetScriptState(acRequest.value("object", 0u), acRequest.value("script", std::string()).c_str(),
                                                                    acRequest.value("state", std::string()).c_str()))
        return Error("no such script on that object");
    const auto cState = EngineCalls::GetScriptState(acRequest.value("object", 0u), acRequest.value("script", std::string()).c_str());
    if (!cState)
        return Error("no such script on that object");
    return {{"ok", true}, {"state", *cState}};
}

// {"cmd": "script_stacks"}: the VM's running stacks, each its frames innermost first ("Script.Function") and its
// state (0 running, 3 waiting on a latent function, 4-6 on another stack), freeze state, and per frame the stack
// inside that frame's script object now ("holders", 0 for none).
nlohmann::json ScriptStacks(Harness&, const nlohmann::json&)
{
    auto stacks = nlohmann::json::array();
    for (const auto& cStack : EngineCalls::GetRunningScripts())
        stacks.push_back({{"id", cStack.Id}, {"frames", cStack.Frames}, {"state", cStack.State}, {"freeze", cStack.Freeze}, {"holders", cStack.Holders}});
    return {{"ok", true}, {"stacks", stacks}};
}

// {"cmd": "script_var", "object": id, "script": name, "var": name, "value"?: number, "form"?: id}: a script
// variable or auto property (its "::<Name>_var"), set first when a value is given (a number, or a form for an object).
nlohmann::json ScriptVar(Harness&, const nlohmann::json& acRequest)
{
    const auto cObject = acRequest.value("object", 0u);
    const auto cScript = acRequest.value("script", std::string());
    auto name = acRequest.value("var", std::string());
    if (!EngineCalls::GetScriptVariable(cObject, cScript.c_str(), name.c_str()))
        name = "::" + name + "_var";
    if (acRequest.contains("value") && !EngineCalls::SetScriptVariable(cObject, cScript.c_str(), name.c_str(), acRequest["value"].get<double>()))
        return Error("no such int, float or bool variable");
    if (acRequest.contains("form") && !EngineCalls::SetScriptVariableForm(cObject, cScript.c_str(), name.c_str(), acRequest.value("form", 0u)))
        return Error("no such object variable, or no such form");
    const auto cValue = EngineCalls::GetScriptVariable(cObject, cScript.c_str(), name.c_str());
    if (!cValue)
        return Error("no such script on that object, or no such variable");
    nlohmann::json value = nullptr;
    switch (cValue->Type)
    {
    case 2: value = cValue->String; break;
    case 3: value = cValue->Int; break;
    case 4: value = cValue->Float; break;
    case 5: value = cValue->Bool; break;
    default: value = cValue->Form;
    }
    return {{"ok", true}, {"name", name}, {"type", cValue->Type}, {"value", value}};
}

// {"cmd": "global_natives", "class": name}: the class's global natives, each with whether it acts on this game's
// player (NativeReach): {name: bool}.
nlohmann::json GlobalNatives(Harness&, const nlohmann::json& acRequest)
{
    const auto cNatives = EngineCalls::GetGlobalNatives(acRequest.value("class", std::string()).c_str());
    if (!cNatives)
        return Error("no such script class in the VM");
    auto natives = nlohmann::json::object();
    for (const auto& acNative : *cNatives)
        natives[acNative.Name] = acNative.ReachesThisPlayer;
    return {{"ok", true}, {"natives", natives}};
}

// {"cmd": "form", "form": id}: the form's type (TESForm::formType), name, owner (a reference's) and whether the player
// knows it and has it unlocked (a word of power).
nlohmann::json Form(Harness&, const nlohmann::json& acRequest)
{
    auto& forms = World::Get().GetFormBridge();
    const uint32_t cForm = acRequest.value("form", 0u);
    if (!forms.FormExists(cForm))
        return Error("no such form");
    return {{"ok", true}, {"type", forms.GetFormType(cForm)}, {"name", forms.GetFormName(cForm)}, {"owner", EngineCalls::GetOwner(cForm)},
            {"known", EngineCalls::GetPlayerKnows(cForm).value_or(false)}, {"unlocked", EngineCalls::GetUnlocked(cForm).value_or(false)}};
}

// {"cmd": "form_known", "form": id, "known": bool, "unlocked"?: bool}: the player knows the form (a word of power) or
// not, and has it unlocked or not.
nlohmann::json FormKnown(Harness&, const nlohmann::json& acRequest)
{
    const uint32_t cForm = acRequest.value("form", 0u);
    if (!EngineCalls::SetPlayerKnows(cForm, acRequest.value("known", false)))
        return Error("no such form");
    if (acRequest.contains("unlocked"))
        EngineCalls::SetUnlocked(cForm, acRequest.value("unlocked", false));
    return {{"ok", true}};
}

// {"cmd": "item_count", "object": id, "item": id}: how many of that item the reference holds.
nlohmann::json ItemCount(Harness&, const nlohmann::json& acRequest)
{
    // "form" alone: the player's count of it.
    const auto cCount = EngineCalls::GetItemCount(acRequest.value("object", 0x14u), acRequest.value("item", acRequest.value("form", 0u)));
    if (!cCount)
        return Error("no such object or item, or it holds no inventory");
    return {{"ok", true}, {"count", *cCount}};
}

// {"cmd": "container_items", "object": id}: every item its container lists or holds, with its count.
nlohmann::json ContainerItems(Harness&, const nlohmann::json& acRequest)
{
    const auto cItems = EngineCalls::GetContainerItems(acRequest.value("object", 0u));
    if (!cItems)
        return Error("no such object, or it has no container");
    auto items = nlohmann::json::array();
    for (const auto& [cItem, cCount] : *cItems)
        items.push_back({{"item", cItem}, {"count", cCount}});
    return {{"ok", true}, {"items", items}};
}

// {"cmd": "recipe", "form": id}: a player-made potion or poison's recipe, by its session id (the same in every game).
nlohmann::json RecipeOf(Harness&, const nlohmann::json& acRequest)
{
    const auto cRecipe = AlchemyItem::RecipeOf(TESForm::GetById(acRequest.value("form", 0u)));
    if (!cRecipe)
        return Error("not a player-made potion or poison");
    auto effects = nlohmann::json::array();
    for (const auto& cEffect : cRecipe->Effects)
        effects.push_back({{"effect", ToGame(cEffect.EffectId)}, {"magnitude", cEffect.Magnitude}, {"duration", cEffect.Duration}});
    return {{"ok", true}, {"id", cRecipe->Id().BaseId}, {"poison", cRecipe->IsPoison}, {"effects", effects}};
}

// An item with its extra data as the commands read and write it: base and enchantment (and poison) form ids, health
// (tempering, 1 none), enchantment charge, its name.
nlohmann::json StackJson(const Inventory::Entry& acItem)
{
    return {{"item", ItemForm(acItem.BaseId)},
            {"count", acItem.Count},
            {"worn", acItem.ExtraWorn},
            {"worn_left", acItem.ExtraWornLeft},
            {"health", acItem.ExtraHealth},
            {"enchantment", acItem.ExtraEnchantId.ModId == 0xFFFFFFFF ? 0xFF000000 | acItem.ExtraEnchantId.BaseId : ToGame(acItem.ExtraEnchantId)},
            {"enchant_charge", acItem.ExtraEnchantCharge},
            {"charge", acItem.ExtraCharge},
            {"poison", ItemForm(acItem.ExtraPoisonId)},
            {"poison_count", acItem.ExtraPoisonCount},
            {"soul", acItem.ExtraSoulLevel},
            {"name", acItem.ExtraName},
            {"owner", ToGame(acItem.ExtraOwner)}};
}

// {"cmd": "sky", "region": id}: the weather shown and fading out, the fade's progress, the forced, default and set
// (a script's or the console's, Sky::s_pSetWeather) weathers, the player's weather region, whether its list holds the shown weather, and the weather a region holds
// (the given one, else the player's: TESRegion's own, weather.md). Ids are this game's form ids, 0 for none.
nlohmann::json SkyCommand(Harness&, const nlohmann::json& acRequest)
{
    const Sky* pSky = Sky::Get();
    if (!pSky)
        return Error("no sky");
    const auto id = [](const TESForm* apForm) { return apForm ? apForm->formID : 0u; };
    const TESRegion* pPlayers = Sky::PlayerWeatherRegion();
    const TESRegion* pAsked = pPlayers;
    if (const uint32_t cRegion = acRequest.value("region", 0u))
        pAsked = Cast<TESRegion>(TESForm::GetById(cRegion));
    return {{"ok", true}, {"weather", id(pSky->pCurrentWeather)},
            {"last", id(pSky->pLastWeather)}, {"pct", pSky->currentWeatherPct},
            {"override", id(pSky->pOverrideWeather)},
            {"default", id(pSky->pDefaultWeather)}, {"set", id(Sky::s_pSetWeather)},
            {"region", id(pPlayers)}, {"allowed", pPlayers && pSky->pCurrentWeather && pPlayers->HasWeather(pSky->pCurrentWeather)},
            {"region_weather", pAsked ? id(pAsked->pCurrentWeather) : 0u}};
}

// {"cmd": "item_stacks", "object": id}: a loose item's own count and extra data, or each stack with extra data a
// container or actor holds (StackJson's fields).
nlohmann::json ItemStacks(Harness&, const nlohmann::json& acRequest)
{
    const auto cStacks = EngineCalls::GetItemStacks(acRequest.value("object", 0x14u));
    if (!cStacks)
        return Error("no such object");
    auto stacks = nlohmann::json::array();
    for (const auto& cStack : *cStacks)
        stacks.push_back(StackJson(cStack));
    return {{"ok", true}, {"stacks", stacks}};
}

// {"cmd": "give_item", "item": id, "count": 1, "health": 1.4, "enchantment": id, "enchant_charge": 1000, "charge": 800,
// "name": "Old Friend", "holder": id}: the player (or the holder) gets it with that extra data (as an enchanting table's or
// a forge's).
nlohmann::json GiveItem(Harness&, const nlohmann::json& acRequest)
{
    Inventory::Entry item;
    item.BaseId = ToSession(acRequest.value("item", 0u)).value_or(GameId{});
    item.Count = acRequest.value("count", 1);
    item.ExtraHealth = acRequest.value("health", 0.f);
    item.ExtraEnchantId = ToSession(acRequest.value("enchantment", 0u)).value_or(GameId{});
    item.ExtraEnchantCharge = static_cast<uint16_t>(acRequest.value("enchant_charge", 0u));
    item.ExtraCharge = acRequest.value("charge", 0.f);
    item.ExtraName = acRequest.value("name", std::string());
    if (!EngineCalls::GiveItem(item, acRequest.value("holder", 0u)))
        return Error("no such item, or the holder holds nothing");
    return Ok();
}

// {"cmd": "drop", "item": id, "count": 1, "plain": false}: the player drops it as the inventory's Drop does, its stack
// with extra data (or a plain one); the loose item it made.
nlohmann::json Drop(Harness&, const nlohmann::json& acRequest)
{
    const auto cDropped = EngineCalls::PlayerDrops(acRequest.value("item", 0u), acRequest.value("count", 1), acRequest.value("plain", false));
    if (!cDropped)
        return Error("the player holds no such stack, or the drop made no loose item");
    return {{"ok", true}, {"object", *cDropped}};
}

// {"cmd": "store", "item": id, "count": 1, "container": id, "plain": false}: the player stores it in the container as the
// container menu's Store does, its stack with extra data (or a plain one); no container: removes that stack.
nlohmann::json Store(Harness&, const nlohmann::json& acRequest)
{
    if (!EngineCalls::PlayerStores(acRequest.value("item", 0u), acRequest.value("count", 1), acRequest.value("container", 0u),
                                   acRequest.value("plain", false)))
        return Error("the player holds no such stack, or no such container");
    return Ok();
}

// {"cmd": "improve", "item": id, "health": 1.2, "enchantment": id, "charge": 1000}: the player's stack of the item with
// extra data tempered and/or enchanted as the smithing and enchanting tables do (EngineCalls::PlayerImproves).
nlohmann::json Improve(Harness&, const nlohmann::json& acRequest)
{
    if (!EngineCalls::PlayerImproves(acRequest.value("item", 0u), acRequest.value("health", 0.f), acRequest.value("enchantment", 0u),
                                     static_cast<uint16_t>(acRequest.value("charge", 0u))))
        return Error("the player holds no such stack with extra data, or no such enchantment");
    return Ok();
}

// {"cmd": "inventory_entry", "object": id, "item": id}: the item on the holder, every way it is counted
// (EngineCalls::GetInventoryEntry).
nlohmann::json InventoryEntry(Harness&, const nlohmann::json& acRequest)
{
    const auto cRead = EngineCalls::GetInventoryEntry(acRequest.value("object", 0u), acRequest.value("item", 0u));
    if (!cRead)
        return Error("no such holder or item");
    auto base = nlohmann::json::array();
    for (const auto& [cForm, cCount] : cRead->Base)
        base.push_back({{"form", cForm}, {"count", cCount}});
    auto lists = nlohmann::json::array();
    for (const auto& [cCount, cTypes] : cRead->Lists)
        lists.push_back({{"count", cCount}, {"types", cTypes}});
    return {{"ok", true}, {"base", base}, {"has_entry", cRead->HasEntry}, {"delta", cRead->Delta}, {"lists", lists},
            {"count", cRead->Count}, {"listed", cRead->Listed}};
}

// {"cmd": "stack_extras", "object": id, "item": id}: each of the holder's stacks of the item with an extra data list,
// its count and the extra data types it holds (EngineCalls::GetStackExtraTypes).
nlohmann::json StackExtras(Harness&, const nlohmann::json& acRequest)
{
    const auto cStacks = EngineCalls::GetStackExtraTypes(acRequest.value("object", 0u), acRequest.value("item", 0u));
    if (!cStacks)
        return Error("no such holder or item");
    auto stacks = nlohmann::json::array();
    for (const auto& [cCount, cTypes] : *cStacks)
        stacks.push_back({{"count", cCount}, {"types", cTypes}});
    return {{"ok", true}, {"stacks", stacks}};
}

// {"cmd": "ragdoll", "actor": id}: the actor's ragdoll bodies in order: motion type (4 keyframed), awake, position,
// rotation (x, y, z, w) and velocity in game units; its character controller's flags and filter info; and its ragdoll
// driver's controllers and the graph output tracks they follow (GetRagdollDriver); and the body the crosshair picked
// ("picked": what a grab springs, its index in this ragdoll or -1).
nlohmann::json Ragdoll(Harness&, const nlohmann::json& acRequest)
{
    const auto cBodies = EngineCalls::GetRagdoll(acRequest.value("actor", 0u));
    if (!cBodies)
        return Error("no such actor");
    auto bodies = nlohmann::json::array();
    for (const auto& cBody : *cBodies)
        bodies.push_back({{"in_world", cBody.InWorld}, {"motion", cBody.Motion}, {"awake", cBody.Awake}, {"position", cBody.Position},
                          {"rotation", cBody.Rotation}, {"velocity", cBody.Velocity},
                          {"bone", cBody.HasBone ? nlohmann::json(cBody.Bone) : nlohmann::json()}});
    nlohmann::json result = {{"ok", true}, {"bodies", bodies}};
    if (const auto cController = EngineCalls::GetController(acRequest.value("actor", 0u)))
        result["controller"] = {{"flags", cController->Flags}, {"filter", cController->Filter}};
    if (const auto cDriver = EngineCalls::GetRagdollDriver(acRequest.value("actor", 0u)))
        result["driver"] = {{"enabled", cDriver->Enabled}, {"powered", cDriver->Powered}, {"rigid_body", cDriver->RigidBody},
                            {"pose_was_used", cDriver->PoseWasUsed}, {"all_keyframed", cDriver->AllKeyframed},
                            {"steps_physics", cDriver->StepsPhysics}, {"listed", cDriver->Listed},
                            {"tracks", {{"rigid_body", cDriver->Tracks[0]}, {"powered", cDriver->Tracks[1]},
                                        {"keyframed_bones", cDriver->Tracks[2]}, {"keyframe_targets", cDriver->Tracks[3]}}},
                            {"keyframed_bone_values", cDriver->KeyframedBones}};
    if (const auto cMass = EngineCalls::GetActorMass(acRequest.value("actor", 0u)))
        result["mass"] = {{"total", cMass->Total}, {"ragdoll", cMass->Ragdoll}, {"held", cMass->Held}};
    if (const auto cPicked = EngineCalls::GetCrosshairCollider(acRequest.value("actor", 0u)))
        result["picked"] = {{"ragdoll_index", cPicked->RagdollIndex}, {"layer", cPicked->Filter & 0x7F}, {"group", cPicked->Filter >> 16},
                            {"motion", cPicked->Motion}};
    return result;
}

// {"cmd": "skeleton", "actor": id}: what the actor's active graph writes its pose into against its drawn 3D (GetSkeleton).
nlohmann::json Skeleton(Harness&, const nlohmann::json& acRequest)
{
    const auto cRead = EngineCalls::GetSkeleton(acRequest.value("actor", 0u));
    if (!cRead)
        return Error("no such actor, 3D or graph");
    auto nodes = nlohmann::json::array();
    for (const auto& cNode : cRead->Nodes)
        nodes.push_back({{"name", cNode.Name}, {"drawn", cNode.Drawn}, {"written", cNode.Written}, {"local", cNode.Local}, {"world", cNode.World},
                         {"blend", cNode.Blend}, {"blend_motion", cNode.BlendMotion}});
    return {{"ok", true}, {"root_is_drawn", cRead->RootIsDrawn}, {"bone_nodes", cRead->BoneNodes}, {"world_from_model", cRead->WorldFromModel}, {"nodes", nodes}};
}

// {"cmd": "ragdoll_contacts", "actor": id}: what each ragdoll body is paired with in Havok (GetRagdollContacts): body,
// partner layer, group, motion (-1 a phantom), reference, and its index in this ragdoll (-1 another's).
nlohmann::json RagdollContacts(Harness&, const nlohmann::json& acRequest)
{
    const auto cContacts = EngineCalls::GetRagdollContacts(acRequest.value("actor", 0u));
    if (!cContacts)
        return Error("no such actor");
    auto contacts = nlohmann::json::array();
    for (const auto& cContact : *cContacts)
        contacts.push_back({{"body", cContact.Body}, {"layer", cContact.Filter & 0x7F}, {"group", cContact.Filter >> 16},
                            {"motion", cContact.Motion}, {"ref", cContact.Reference}, {"ragdoll_index", cContact.RagdollIndex},
                            {"node", cContact.Node}});
    return {{"ok", true}, {"contacts", contacts}};
}

// {"cmd": "controller", "actor": id}: the actor's character controller: flags, filter, state (0 ground, 2 air), size, its
// capsule's position, velocity and last step's velocity, and the actor's position, in game units.
nlohmann::json Controller(Harness&, const nlohmann::json& acRequest)
{
    const auto cRead = EngineCalls::GetController(acRequest.value("actor", 0u));
    if (!cRead)
        return Error("no actor or controller");
    return {{"ok", true}, {"flags", cRead->Flags}, {"filter", cRead->Filter}, {"state", cRead->State}, {"size", cRead->Size},
            {"position", cRead->Position}, {"velocity", cRead->Velocity}, {"step_velocity", cRead->StepVelocity},
            {"actor_position", cRead->ActorPosition}};
}

nlohmann::json RayJson(const EngineCalls::RayHit& acHit)
{
    if (!acHit.Hit)
        return {{"hit", false}, {"distance", acHit.Distance}};
    return {{"hit", true}, {"point", acHit.Point}, {"normal", acHit.Normal}, {"distance", acHit.Distance},
            {"ref", acHit.Reference}, {"layer", acHit.Layer}};
}

// {"cmd": "ray", "from": [x, y, z], "to": [x, y, z], "layer": 30}: the first collision on that line as the layer sees it
// (30, the character controller's: what stops a player walking): point, normal, distance, its reference and layer.
nlohmann::json Ray(Harness&, const nlohmann::json& acRequest)
{
    if (!acRequest.contains("from") || !acRequest.contains("to"))
        return Error("from and to needed");
    const auto cFrom = acRequest["from"].get<std::array<float, 3>>();
    const auto cTo = acRequest["to"].get<std::array<float, 3>>();
    const auto cHit = EngineCalls::CastRay(cFrom.data(), cTo.data(), acRequest.value("layer", 30u));
    if (!cHit)
        return Error("no physics world, or this frame's picks are spent");
    return {{"ok", true}, {"ray", RayJson(*cHit)}};
}

// {"cmd": "surroundings", "spot": [x, y, z], "radius": 500}: what is around a spot (the player's feet by default), as a
// walking player meets it: the floor below and the ceiling above, and rings of rays at knee (30) and chest (100)
// height in 16 directions (bearing 0 north, 90 east), each the first collision within the radius.
nlohmann::json Surroundings(Harness&, const nlohmann::json& acRequest)
{
    std::array<float, 3> at{};
    if (acRequest.contains("spot")) // not "at": any request with "at" is scheduled (Commands.cpp)
        at = acRequest["spot"].get<std::array<float, 3>>();
    else
        World::Get().GetActorBridge().GetActorPosition(0x14, at[0], at[1], at[2]);
    const float cRadius = acRequest.value("radius", 500.f);
    const auto cCast = [](std::array<float, 3> aFrom, std::array<float, 3> aTo) { return EngineCalls::CastRay(aFrom.data(), aTo.data()); };
    const auto cFloor = cCast({at[0], at[1], at[2] + 60.f}, {at[0], at[1], at[2] - 1000.f});
    const auto cCeiling = cCast({at[0], at[1], at[2] + 60.f}, {at[0], at[1], at[2] + 2000.f});
    if (!cFloor || !cCeiling)
        return Error("no physics world, or this frame's picks are spent");
    auto rings = nlohmann::json::object();
    for (const float cHeight : {30.f, 100.f})
    {
        auto ring = nlohmann::json::array();
        for (int bearing = 0; bearing < 360; bearing += 360 / 16)
        {
            const float cRadians = glm::radians(static_cast<float>(bearing));
            const std::array<float, 3> cFrom{at[0], at[1], at[2] + cHeight};
            const std::array<float, 3> cTo{at[0] + std::sin(cRadians) * cRadius, at[1] + std::cos(cRadians) * cRadius, at[2] + cHeight};
            const auto cHit = cCast(cFrom, cTo);
            if (!cHit)
                return Error("this frame's picks are spent");
            auto ray = RayJson(*cHit);
            ray["bearing"] = bearing;
            ring.push_back(ray);
        }
        rings[cHeight < 50.f ? "knee" : "chest"] = ring;
    }
    return {{"ok", true}, {"at", at}, {"floor", RayJson(*cFloor)}, {"ceiling", RayJson(*cCeiling)}, {"rings", rings}};
}

// {"cmd": "terrain", "at", "radius", "cell", "up", "down", "toward"}: starts a scan of the ground around a spot as a
// walking player meets it (TerrainScan); its ticket. {"cmd": "terrain_result", "ticket"}: the scan once done.
nlohmann::json Terrain(Harness& aHarness, const nlohmann::json& acRequest)
{
    return {{"ok", true}, {"ticket", aHarness.Terrain.Start(acRequest)}};
}

nlohmann::json TerrainResult(Harness& aHarness, const nlohmann::json& acRequest)
{
    return aHarness.Terrain.Result(acRequest.value("ticket", 0u));
}

// {"cmd": "menu_var", "menu": "ContainerMenu", "path": "_root.Menu_mc.bFadedIn"}: a number, boolean or string in an
// open menu's movie.
nlohmann::json MenuVar(Harness&, const nlohmann::json& acRequest)
{
    const auto cMenu = acRequest.value("menu", std::string());
    const auto cPath = acRequest.value("path", std::string());
    if (const auto cValue = EngineCalls::GetMenuVariable(cMenu.c_str(), cPath.c_str()))
        return {{"ok", true}, {"value", *cValue}};
    if (const auto cText = EngineCalls::GetMenuText(cMenu.c_str(), cPath.c_str()))
        return {{"ok", true}, {"value", *cText}};
    return Error("no such menu open, or no number, boolean or string there");
}

// {"cmd": "hud_messages"}: the HUD's latest notifications here, the newest last, and how many it showed in all
// (TestHarness::HudMessages).
nlohmann::json HudMessagesShown(Harness&, const nlohmann::json&)
{
    uint64_t shown{};
    auto messages = HudMessages::Recent(shown);
    return {{"ok", true}, {"messages", std::move(messages)}, {"shown", shown}};
}

// {"cmd": "ref_enabled", "object": id}: whether the reference is enabled in this game.
nlohmann::json RefEnabled(Harness&, const nlohmann::json& acRequest)
{
    const auto cEnabled = EngineCalls::IsReferenceEnabled(acRequest.value("object", 0u));
    if (!cEnabled)
        return Error("no such reference");
    return {{"ok", true}, {"enabled", *cEnabled}};
}

// {"cmd": "destruction", "object": id}: a destructible's health (-1 undamaged), destroyed flag, stage model, 3D.
nlohmann::json DestructionState(Harness&, const nlohmann::json& acRequest)
{
    const auto cState = EngineCalls::GetDestruction(acRequest.value("object", 0u));
    if (!cState)
        return Error("no such reference");
    return {{"ok", true}, {"health", cState->Health}, {"destroyed", cState->Destroyed}, {"stage_model", cState->StageModel}, {"has_3d", cState->Has3D}};
}

// {"cmd": "actor_place", "actor": id}: where this game has the actor, loaded or not, whether it is a copy here and
// still loading (kStillLoading: a spawn for it waits), its running package and process level (-1: no process), where the
// game placed it (home: GetEditorLocation 19514), whether its parent cell is attached here and, for a mount, whether a
// get-off may dismount at once (mount_point_clear), whether it is persistent (kept as its cell unloads), and its
// stored package pair (ExtraPackage, ExtraPackageData).
nlohmann::json ActorPlace(Harness&, const nlohmann::json& acRequest)
{
    auto& actors = World::Get().GetActorBridge();
    const uint32_t cActor = acRequest.value("actor", 0u);
    if (!actors.ActorExists(cActor))
        return Error("no such actor");
    float position[3]{};
    actors.GetActorPosition(cActor, position[0], position[1], position[2]);
    const auto cLevel = EngineCalls::GetProcessLevel(cActor);
    nlohmann::json home;
    if (const auto cHome = EngineCalls::GetEditorHome(cActor))
        home = {{"world_or_cell", cHome->WorldOrCell}, {"position", {cHome->Position[0], cHome->Position[1], cHome->Position[2]}}};
    const auto cRuntime = EngineCalls::ReadActorRuntime(cActor);
    return {{"ok", true},
            {"home", home},
            {"cell_attached", EngineCalls::IsParentCellAttached(cActor)},
            {"cell", actors.GetActorParentCellFormId(cActor)},
            {"worldspace", actors.GetActorWorldSpaceFormId(cActor)},
            {"position", {position[0], position[1], position[2]}},
            {"has_3d", actors.ActorHas3D(cActor)},
            {"disabled", actors.IsActorDisabled(cActor)},
            {"deleted", actors.IsActorDeleted(cActor)},
            {"still_loading", actors.IsActorStillLoading(cActor)},
            {"copy", actors.IsActorCopy(cActor)},
            {"package", actors.GetActorAiFields(cActor).PackageId},
            {"process_level", cLevel ? int(*cLevel) : -1},
            {"mount_point_clear", EngineCalls::MountPointClear(cActor).value_or(false)},
            {"persistent", cRuntime && cRuntime->Persistent},
            {"extra_package", cRuntime && cRuntime->ExtraPackage},
            {"extra_package_data", cRuntime && cRuntime->ExtraPackageData}};
}

// {"cmd": "is_current_package", "actor": id, "package": id}: the condition GetIsCurrentPackage on the actor here.
nlohmann::json IsCurrentPackage(Harness&, const nlohmann::json& acRequest)
{
    const auto cResult = EngineCalls::IsCurrentPackage(acRequest.value("actor", 0u), acRequest.value("package", 0u));
    if (!cResult)
        return Error("no such actor or package");
    return {{"ok", true}, {"result", *cResult}};
}

// {"cmd": "faction_rank", "actor": id, "faction": id}: the condition GetFactionRank on the actor here (-1: none).
nlohmann::json FactionRank(Harness&, const nlohmann::json& acRequest)
{
    const auto cResult = EngineCalls::GetFactionRank(acRequest.value("actor", 0u), acRequest.value("faction", 0u));
    if (!cResult)
        return Error("no such actor or faction");
    return {{"ok", true}, {"result", *cResult}};
}

// {"cmd": "relationship_rank", "actor": id, "other": id}: the condition GetRelationshipRank of the actor with the other.
nlohmann::json RelationshipRank(Harness&, const nlohmann::json& acRequest)
{
    const auto cResult = EngineCalls::GetRelationshipRank(acRequest.value("actor", 0u), acRequest.value("other", 0u));
    if (!cResult)
        return Error("no such actor");
    return {{"ok", true}, {"result", *cResult}};
}

// {"cmd": "reference_effects", "form": id}: the reference effects playing on the reference or facing it.
nlohmann::json ReferenceEffects(Harness&, const nlohmann::json& acRequest)
{
    nlohmann::json effects = nlohmann::json::array();
    for (const auto& cEffect : EngineCalls::GetReferenceEffects(acRequest.value("form", 0u)))
        effects.push_back({{"shader", cEffect.Shader}, {"form", cEffect.Form}, {"target", cEffect.Target},
                           {"aim_target", cEffect.AimTarget}, {"finished", cEffect.Finished}, {"at_camera", cEffect.AtCamera},
                           {"attached", cEffect.Attached}, {"loaded", cEffect.Loaded}, {"in_scene", cEffect.InScene},
                           {"hidden", cEffect.Hidden},
                           {"position", {cEffect.Position.x, cEffect.Position.y, cEffect.Position.z}}});
    return {{"ok", true}, {"effects", effects}};
}

// {"cmd": "activate", "object": id}: the player activates it (as pressing E on it).
nlohmann::json Activate(Harness&, const nlohmann::json& acRequest)
{
    auto& forms = World::Get().GetFormBridge();
    const uint32_t cObject = acRequest.value("object", 0u);
    if (!forms.FormExists(cObject))
        return Error("no such object");
    spdlog::info("Activate (rpc): {:X}", cObject);
    EngineCalls::PlayerActivates(cObject);
    return Ok();
}

// {"cmd": "lock", "object": id, "locked": true, "level": 50}: changes its lock as the game does (the
// lock-change hook sees it).
nlohmann::json Lock(Harness&, const nlohmann::json& acRequest)
{
    auto& forms = World::Get().GetFormBridge();
    const uint32_t cObject = acRequest.value("object", 0u);
    if (!forms.FormExists(cObject))
        return Error("no such object");
    spdlog::info("Lock (rpc): {:X} {}", cObject, acRequest.value("locked", true));
    EngineCalls::ChangeLockAsGame(cObject, acRequest.value("locked", true), uint8_t(acRequest.value("level", 0u)));
    return Ok();
}

// {"cmd": "door_lock", "object": id}: who holds a door's lock (its own, or its linked door's) and their change flags.
nlohmann::json DoorLock(Harness&, const nlohmann::json& acRequest)
{
    const auto c = EngineCalls::GetDoorLock(acRequest.value("object", 0u));
    if (!c.Exists)
        return Error("no such object");
    return {{"ok", true},
            {"own_lock", c.OwnLock}, {"locked", c.Locked}, {"level", c.Level}, {"changes", c.Changes},
            {"linked", c.Linked}, {"linked_exists", c.LinkedExists}, {"linked_own_lock", c.LinkedOwnLock},
            {"linked_locked", c.LinkedLocked}, {"linked_level", c.LinkedLevel}, {"linked_changes", c.LinkedChanges}};
}

// {"cmd": "door_open", "object": id, "open": false, "snap": true}: sets a door's or container's state in this game only
// (staging: puts a door back the way a scenario found it).
nlohmann::json DoorOpen(Harness&, const nlohmann::json& acRequest)
{
    const uint32_t cObject = acRequest.value("object", 0u);
    if (!EngineCalls::SetDoorOpen(cObject, acRequest.value("open", false), acRequest.value("snap", true)))
        return Error("no such door or container");
    spdlog::info("Door (rpc): {:X} open {}", cObject, acRequest.value("open", false));
    return Ok();
}

// {"cmd": "dialogue"}: the player's conversation: whether the menu is open, the speaker, the options in order.
nlohmann::json Dialogue(Harness&, const nlohmann::json&)
{
    const EngineCalls::DialogueState cState = EngineCalls::GetDialogue();
    nlohmann::json options = nlohmann::json::array();
    for (const auto& cOption : cState.Options)
        options.push_back({{"text", cOption.Text}, {"topic", cOption.Topic}, {"info", cOption.Info}, {"quest", cOption.Quest}});
    return {{"ok", true},
            {"menu", EngineCalls::IsMenuOpen("Dialogue Menu")},
            {"open", cState.MenuOpen},
            {"speaker", cState.Speaker},
            // Its line still voiced (Actor::IsTalking 37266): the next response's or the list's voice ready locks the SWF.
            {"speaker_talking", cState.Speaker && Diagnostics::EngineReads::IsTalking(cState.Speaker)},
            {"frame", World::Get().GetFrameStats().Frames}, // the frame these were read on
            {"skip_head", cState.SkipHead},
            {"current_info", cState.CurrentInfo},
            {"last_info", cState.LastInfo},
            {"root_info", cState.RootInfo},
            {"picked", {{"info", cState.PickedInfo}, {"choices", cState.PickedChoices}}},
            {"last_selected", {{"info", cState.LastSelectedInfo}, {"choices", cState.LastSelectedChoices}}},
            {"last_speaker", cState.LastSpeaker},
            {"flags", [&] {
                 nlohmann::json flags = nlohmann::json::object();
                 for (const auto& [cpName, cSet] : cState.Flags)
                     flags[cpName] = cSet;
                 return flags;
             }()},
            {"options", options},
            {"swf", {{"allow_progress", cState.AllowProgress}, {"state", cState.SwfState}, {"selected", cState.Selected},
                     {"cursor", cState.CursorTopic}, {"cursor_index", cState.CursorIndex}}}};
}

// {"cmd": "dialogue_trace"}: this game's conversation changes since the last take (DialogueTrace).
nlohmann::json DialogueTraceCommand(Harness& aHarness, const nlohmann::json&)
{
    return {{"ok", true}, {"entries", aHarness.Dialogue.Take()}};
}

// {"cmd": "force_greet", "actor": id}: the actor starts a conversation with the player (its ForceGreet package).
nlohmann::json ForceGreet(Harness&, const nlohmann::json& acRequest)
{
    const uint32_t cActor = acRequest.value("actor", 0u);
    spdlog::info("Force greet (rpc): {:X}", cActor);
    return {{"ok", true}, {"started", EngineCalls::ForceGreet(cActor)}};
}

// {"cmd": "info_said", "info": id, "said": false}: whether the line is marked said; with said, set first.
nlohmann::json InfoSaid(Harness&, const nlohmann::json& acRequest)
{
    std::optional<bool> said;
    if (acRequest.contains("said"))
        said = acRequest.value("said", false);
    const auto cSaid = EngineCalls::SetInfoSaid(acRequest.value("info", 0u), said);
    if (!cSaid)
        return Error("no such line");
    return {{"ok", true}, {"said", *cSaid}};
}

// {"cmd": "judged_line", "topic": id, "speaker": id, "player": id}: the line the speaker would say for the topic,
// judged for that player (a guest's character as the player); 0 for none.
nlohmann::json JudgedLine(Harness&, const nlohmann::json& acRequest)
{
    const auto cLine = EngineCalls::GetJudgedLine(acRequest.value("topic", 0u), acRequest.value("speaker", 0u), acRequest.value("player", 0x14u));
    if (!cLine)
        return Error("no such topic, speaker or player");
    return {{"ok", true}, {"line", *cLine}};
}

// {"cmd": "info_conditions", "info": id, "speaker": id, "player": id}: each of the line's conditions evaluated alone,
// judged for that player (EngineCalls::CheckInfoConditions).
nlohmann::json InfoConditions(Harness&, const nlohmann::json& acRequest)
{
    auto conditions = nlohmann::json::array();
    for (const auto& cCondition : EngineCalls::CheckInfoConditions(acRequest.value("info", 0u), acRequest.value("speaker", 0u),
                                                                   acRequest.value("player", 0x14u)))
        conditions.push_back({{"function", cCondition.Function},
                              {"op", cCondition.OpCode},
                              {"or", cCondition.Or},
                              {"run_on", cCondition.RunOn},
                              {"comparison", cCondition.Comparison},
                              {"true", cCondition.True}});
    return {{"ok", true}, {"conditions", conditions}};
}

// {"cmd": "info_responses", "info": id}: the line's responses as the engine loads them (EngineCalls::GetInfoResponses).
nlohmann::json InfoResponsesCommand(Harness&, const nlohmann::json& acRequest)
{
    const auto cResponses = EngineCalls::GetInfoResponses(acRequest.value("info", 0u));
    if (!cResponses)
        return Error("no such line");
    return {{"ok", true}, {"data_info", cResponses->DataInfo}, {"file_offset", cResponses->FileOffset}, {"texts", cResponses->Texts}};
}

// {"cmd": "dialogue_pick", "index": n}: says the conversation's option n, as clicking it does (no menu needed).
nlohmann::json DialoguePick(Harness&, const nlohmann::json& acRequest)
{
    if (!EngineCalls::PickDialogue(acRequest.value("index", 0u)))
        return Error("no conversation");
    return Ok();
}

// {"cmd": "skill", "index": actor value}: the player's skill level and its experience toward the next one. With
// "actor": that actor's value (a copy's, as this game's scripts read it).
nlohmann::json Skill(Harness&, const nlohmann::json& acRequest)
{
    const uint32_t cIndex = acRequest.value("index", 0u);
    if (acRequest.contains("actor"))
        return {{"ok", true}, {"level", EngineCalls::GetActorValue(acRequest.value("actor", 0u), cIndex)}};
    return {{"ok", true}, {"level", EngineCalls::GetPlayerActorValue(cIndex)}, {"experience", EngineCalls::GetPlayerSkillExperience(cIndex)}};
}

// {"cmd": "trainings", "set": n}: how many times the player trained this level; with set, that count first.
nlohmann::json Trainings(Harness&, const nlohmann::json& acRequest)
{
    if (acRequest.contains("set"))
        EngineCalls::SetPlayerTrainings(acRequest.value("set", 0u));
    return {{"ok", true}, {"count", EngineCalls::GetPlayerTrainings()}};
}

// {"cmd": "camera", "target": id}: what the player's camera shows (EngineCalls::GetCameraView): where it is and looks,
// what its view ray meets, whom it follows and whether a ray from their head reaches it; with a target, where its head
// is on screen.
nlohmann::json Camera(Harness&, const nlohmann::json& acRequest)
{
    const auto cView = EngineCalls::GetCameraView(acRequest.value("target", 0u));
    if (!cView)
        return Error("no camera");
    nlohmann::json response = {{"ok", true},
                               {"state", cView->State},
                               {"position", {cView->Position[0], cView->Position[1], cView->Position[2]}},
                               {"forward", {cView->Forward[0], cView->Forward[1], cView->Forward[2]}},
                               {"yaw", cView->Yaw},
                               {"pitch", cView->Pitch},
                               {"crosshair", cView->Crosshair},
                               {"following", cView->Following},
                               {"looking", cView->Looking ? RayJson(*cView->Looking) : nlohmann::json()}};
    if (cView->Following)
    {
        response["followed_head"] = {cView->FollowedHead[0], cView->FollowedHead[1], cView->FollowedHead[2]};
        response["sight"] = cView->Sight ? RayJson(*cView->Sight) : nlohmann::json();
    }
    if (acRequest.contains("target"))
        response["target"] = {{"on_screen", cView->TargetOnScreen},
                              {"screen", {cView->TargetScreen[0], cView->TargetScreen[1]}},
                              {"off_center", cView->TargetOffCenter}};
    return response;
}

// {"cmd": "screen"}: what a cutscene does to this game's screen (EngineCalls::GetScreenState).
nlohmann::json Screen(Harness&, const nlohmann::json&)
{
    const auto cState = EngineCalls::GetScreenState();
    return {{"ok", true}, {"controls", cState.Controls}, {"imods", cState.Imods}, {"shake", {{"strength", cState.ShakeStrength}, {"seconds", cState.ShakeSeconds}}}};
}

std::function<std::optional<nlohmann::json>(uint32_t)> s_papyrusResults;

// {"cmd": "papyrus_call", "class": name, "function": name, "self"?: form id, "args": [...], "player_action"?: bool}:
// queues the call as a script's: a quest's with no player's action behind it, or (player_action) one this game's
// player's action started (GuestScripts' cause 0x14). Arguments: null (None), bools, integers, floats, strings,
// {"form": id}.
nlohmann::json PapyrusCall(Harness&, const nlohmann::json& acRequest)
{
    std::vector<LocalValue> arguments;
    for (const auto& cArgument : acRequest.value("args", nlohmann::json::array()))
    {
        if (cArgument.is_null())
            arguments.emplace_back(std::monostate{});
        else if (cArgument.is_boolean())
            arguments.emplace_back(cArgument.get<bool>());
        else if (cArgument.is_number_integer())
            arguments.emplace_back(cArgument.get<int32_t>());
        else if (cArgument.is_number())
            arguments.emplace_back(cArgument.get<float>());
        else if (cArgument.is_string())
            arguments.emplace_back(cArgument.get<std::string>());
        else if (cArgument.is_object() && cArgument.contains("form"))
            arguments.emplace_back(LocalForm{cArgument.value("form", 0u)});
        else
            return Error("an argument is not null, a bool, number, string or {\"form\": id}");
    }
    const std::optional<uint32_t> cSelf = acRequest.contains("self") ? std::optional(acRequest.value("self", 0u)) : std::nullopt;
    std::optional<GuestScripts::ScopedCause> cause;
    if (acRequest.value("player_action", false))
        cause.emplace(0x14u);
    // What it returns is kept under its id for papyrus_result (script threads write it).
    static std::mutex s_resultsLock;
    static std::map<uint32_t, nlohmann::json> s_results;
    static uint32_t s_nextId = 1;
    const uint32_t cId = s_nextId++;
    const auto cOnReturn = [cId](LocalValue aResult) {
        nlohmann::json value = std::visit(
            [](const auto& acValue) -> nlohmann::json {
                using T = std::decay_t<decltype(acValue)>;
                if constexpr (std::is_same_v<T, std::monostate>)
                    return nullptr;
                else if constexpr (std::is_same_v<T, LocalForm>)
                    return {{"form", acValue.FormId}};
                else
                    return acValue;
            },
            aResult);
        std::scoped_lock _{s_resultsLock};
        s_results[cId] = std::move(value);
    };
    if (!EngineCalls::QueuePapyrusCall(acRequest.value("class", std::string()), acRequest.value("function", std::string()), cSelf, arguments, cOnReturn))
        return Error("the VM did not queue the call");
    s_papyrusResults = [](uint32_t aId) -> std::optional<nlohmann::json> {
        std::scoped_lock _{s_resultsLock};
        const auto it = s_results.find(aId);
        return it != s_results.end() ? std::optional(it->second) : std::nullopt;
    };
    return {{"ok", true}, {"id", cId}};
}

// {"cmd": "papyrus_result", "id": n}: what papyrus_call n returned, once it has ("done").
nlohmann::json PapyrusResult(Harness&, const nlohmann::json& acRequest)
{
    const auto cValue = s_papyrusResults ? s_papyrusResults(acRequest.value("id", 0u)) : std::nullopt;
    return {{"ok", true}, {"done", cValue.has_value()}, {"value", cValue.value_or(nullptr)}};
}

// {"cmd": "add_effect", "spell": id, "target": id, "caster": id, "effect": mgef (default: the spell's first),
// "magnitude": m}: the effect put on the target as its owner applies a request, past our AddTarget hook.
nlohmann::json AddEffect(Harness&, const nlohmann::json& acRequest)
{
    const uint32_t cSpell = acRequest.value("spell", 0u);
    const auto cEffects = EngineCalls::SpellEffects(cSpell);
    const uint32_t cEffect = acRequest.value("effect", cEffects.empty() ? 0u : cEffects.front());
    if (!cEffect)
        return {{"ok", false}, {"error", "the spell has no effect"}};
    World::Get().GetFormBridge().AddMagicTargetEffect(acRequest.value("target", 0x14u), acRequest.value("caster", 0u), cSpell, cEffect,
                                                      acRequest.value("magnitude", 0.f), false, false, false);
    return {{"ok", true}, {"effect", cEffect}, {"effects", cEffects}};
}

// {"cmd": "commanded", "actor": id}: who commands it and whom it commands.
nlohmann::json Commanded(Harness&, const nlohmann::json& acRequest)
{
    const auto cCommanding = EngineCalls::ReadCommanding(acRequest.value("actor", 0x14u));
    return {{"ok", true}, {"commander", cCommanding.Commander}, {"commanded", cCommanding.Commanded}};
}

constexpr Command cCommands[] = {
    {"add_effect", true, &AddEffect},
    {"commanded", true, &Commanded},
    {"combat_targets", true, &ReadCombat},
    {"sight", true, &ReadSight},
    {"status", false, &GetStatus},
    {"world_clock", false, &WorldClock},
    {"counters", false, &CountersCommand},
    {"world_freeze", true, &WorldFreeze},
    {"step", true, &Step},
    {"path_request", true, &PathRequest},
    {"path_probe", true, &PathProbe},
    {"camera", true, &Camera},
    {"screen", true, &Screen},
    {"papyrus_call", true, &PapyrusCall},
    {"papyrus_result", false, &PapyrusResult},
    {"dialogue", true, &Dialogue},
    {"dialogue_trace", false, &DialogueTraceCommand},
    {"dialogue_pick", true, &DialoguePick},
    {"judged_line", true, &JudgedLine},
    {"info_conditions", true, &InfoConditions},
    {"info_responses", true, &InfoResponsesCommand},
    {"item_count", true, &ItemCount},
    {"skill", true, &Skill},
    {"force_greet", true, &ForceGreet},
    {"info_said", true, &InfoSaid},
    {"trainings", true, &Trainings},
    {"graph_bool", true, &GraphBool},
    {"npc_templates", true, &NpcTemplatesCommand},
    {"actor_pools", true, &ActorPoolsCommand},
    {"factions", true, &FactionsCommand},
    {"kill_move_check", true, &KillMoveCheckCommand},
    {"anim_trace", true, &AnimTrace},
    {"body_trace", true, &BodyTraceCommand},
    {"gait", true, &Gait},
    {"jitter", true, &Jitter},
    {"idle_conditions", true, &IdleConditions},
    {"objects", true, &Objects},
    {"world_state", true, nullptr, &WorldState},
    {"quest", true, &Quest},
    {"quest_force_alias", true, &QuestForceAlias},
    {"quest_allow_rerun", true, &QuestAllowRerun},
    {"demote_reference", true, &DemoteReferenceCommand},
    {"global", true, &Global},
    {"form_save", true, &FormSave},
    {"engine_events", false, &GetEngineEvents},
    {"log_trail", false, &GetLogTrail},
    {"form_load", true, &FormLoad},
    {"script_state", true, &ScriptState},
    {"script_var", true, &ScriptVar},
    {"script_stacks", true, &ScriptStacks},
    {"global_natives", true, &GlobalNatives},
    {"form", true, &Form},
    {"form_known", true, &FormKnown},
    {"container_items", true, &ContainerItems},
    {"recipe", true, &RecipeOf},
    {"ragdoll", true, &Ragdoll}, {"skeleton", true, &Skeleton},
    {"ragdoll_contacts", true, &RagdollContacts},
    {"controller", true, &Controller},
    {"ray", true, &Ray},
    {"surroundings", true, &Surroundings},
    {"terrain", true, &Terrain},
    {"terrain_result", true, &TerrainResult},
    {"menu_var", false, &MenuVar},
    {"hud_messages", false, &HudMessagesShown},
    {"ref_enabled", true, &RefEnabled},
    {"destruction", true, &DestructionState},
    {"actor_place", true, &ActorPlace},
    {"is_current_package", true, &IsCurrentPackage},
    {"faction_rank", true, &FactionRank},
    {"relationship_rank", true, &RelationshipRank},
    {"reference_effects", true, &ReferenceEffects},
    {"activate", true, &Activate},
    {"item_stacks", true, &ItemStacks},
    {"sky", true, &SkyCommand},
    {"give_item", true, &GiveItem},
    {"drop", true, &Drop},
    {"store", true, &Store},
    {"improve", true, &Improve},
    {"stack_extras", true, &StackExtras},
    {"inventory_entry", true, &InventoryEntry},
    {"lock", true, &Lock},
    {"door_lock", true, &DoorLock},
    {"door_open", true, &DoorOpen},
    {"graph_state", true, &GraphState},
    {"load_graph_state", true, &LoadGraphState},
    {"graph_machines", true, &GraphMachines},
    {"graph_expressions", true, &GraphExpressions},
    {"graph_stream", true, &GraphStreamCommand},
    {"graph_writers", true, &GraphWriters},
};
} // namespace

std::span<const Command> WorldCommands()
{
    return cCommands;
}
} // namespace TestHarness

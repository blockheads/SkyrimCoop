#include <AI/AIProcess.h>
#include <CallSites.h>
#include <Camera/PlayerCamera.h>
#include <Clocks.h>
#include <Diagnostics/LogRing.h>
#include <copy/CopyTypes.h>
#include <Effects/ActiveEffect.h>
#include <EquipManager.h>
#include <Forms/ActorValueInfo.h>
#include <Functions/Core.h>
#include <Forms/EffectSetting.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESRace.h>
#include <Functions/References.h>
#include <Havok/bhkCharacterController.h>
#include <HeapHistory.h>
#include <Hooks/Handoff.h>
#include <HotReload/Handoff.h>
#include <Magic/EffectItem.h>
#include <Misc/MiddleProcess.h>
#include <Intercepts/Objects.h>
#include <Intercepts/Observers.h>
#include <Play/Online.h>
#include <Play/Runtime.h>
#include <Play/SaveGate.h>
#include <Play/Storage.h>
#include <PlayerCharacter.h>
#include <PluginOwner.h>
#include <ProcAddress.h>
#include <RTTI.h>
#include <SaveLoadManager.h>
#include <TestHarness/CommandServer.h>
#include <TestHarness/Play/Arrivals.h>
#include <TestHarness/ConsoleOutput.h>
#include <TestHarness/ControlFiles.h>
#include <TestHarness/GaitWatch.h>
#include <TestHarness/HudMessages.h>
#include <TestHarness/JsonReply.h>
#include <TestHarness/Play/Carry.h>
#include <TestHarness/Play/ClipProbe.h>
#include <TestHarness/Play/DiagnosticProbe.h>
#include <TestHarness/Play/MenuProbe.h>
#include <TestHarness/Play/SessionProbe.h>
#include <TestHarness/Play/StoryProbes.h>
#include <TestHarness/Play/WakeWatch.h>
#include <TestHarness/Play/DialogueStatus.h>
#include <TestHarness/Play/LocalPlay.h>
#include <TestHarness/Play/LocalSession.h>
#include <TestHarness/Play/Menus.h>
#include <TestHarness/Play/MountStatus.h>
#include <Diagnostics/Snapshot.h>
#include <TestHarness/Play/ActorFixture.h>
#include <TestHarness/Play/WorldFixture.h>
#include <TestHarness/Play/DialogueFixture.h>
#include <TestHarness/Play/GraphFixture.h>
#include <TestHarness/Play/CrimeFixture.h>
#include <TestHarness/Play/ItemFixture.h>
#include <TestHarness/Play/ScriptFixture.h>
#include <TestHarness/Play/ScriptVM.h>
#include <TestHarness/Play/BaselineFixture.h>
#include <TestHarness/Play/BodyFixture.h>
#include <TestHarness/Play/ControlFixture.h>
#include <Ui/LayoutObserver.h>
#include <TestHarness/Play/PairStatus.h>
#include <TestHarness/Play/QuestFixtures.h>
#include <TestHarness/Play/QuestStatus.h>
#include <TestHarness/Play/Population.h>
#include <TestHarness/Play/SpatialStatus.h>
#include <TestHarness/Play/Profiling.h>
#include <TestHarness/Play/ScreenStatus.h>
#include <TestHarness/Play/Time.h>
#include <TestHarness/TestHarness.h>
#include <Wire/Archive.h>
#include <adapters/Holders/Containers.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Inventory/Stacks.h>
#include <adapters/Scripts/Body.h>
#include <adapters/Travel/PlayerTravel.h>
#include <algorithm>
#include <bit>
#include <chrono>
#include <core/Profile.h>
#include <format>
#include <game/Game.h>
#include <hotreload/Exports.h>
#include <inventory/InventoryTypes.h>
#include <join/Installation.h>
#include <join/SaveTransfer.h>
#include <nlohmann/json.hpp>
#include <party/rules/Payment.h>
#include <span>
#include <utility>

namespace TestHarness
{
namespace
{
using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;
namespace Play = Coop::LocalPlay;
std::string Fingerprint(std::string_view aBytes)
{
    std::string hex;
    for (const char byte : SaveTransfer::Digest(aBytes))
        hex += std::format("{:02x}", static_cast<unsigned char>(byte));
    return hex;
}

GaitWatch s_gait;
uint64_t s_frames{};
Clock::time_point s_firstFrame;

ControlFiles s_files;
auto s_commands = Coop::MakePluginOwner<CommandServer>();
LocalSession s_session;
bool s_started{};
Clock::time_point s_nextPoll;
Clock::time_point s_nextStatus;

Json ReloadStatus()
{
    const auto loader = GetModuleHandleW(L"SkyrimCoopLoader.dll");
    if (!loader)
        return nullptr;
    const auto generation = PROC_ADDRESS(loader, SkyrimCoopLoader_Generation);
    const auto error = PROC_ADDRESS(loader, SkyrimCoopLoader_LastError);
    if (!generation || !error)
        return nullptr;
    return {{"generation", generation()}, {"error", error()}};
}

Json SaveRefusals()
{
    using enum Coop::SaveFailure;
    const auto counts = [](Coop::SaveFailure aReason) {
        const auto seen = Coop::Runtime::SaveRefusalCounts(aReason);
        return Json{{"total", seen.total}, {"autosaves", seen.autosaves}};
    };
    return {{"guest_save", counts(GuestSave)},        {"guest_load", counts(GuestLoad)},
            {"unsettled", counts(NotReady)},          {"busy", counts(Busy)},
            {"native_failure", counts(NativeFailed)}, {"record_failure", counts(RecordFailed)},
            {"missing_record", counts(MissingRecord)}, {"cleaning_up", counts(CleaningUp)},
            {"question", counts(Question)},           {"interrupted", counts(Interrupted)}};
}

Json DeathStatus()
{
    const auto screen = Play::ReadDeath();
    const auto* camera = PlayerCamera::Get();
    auto* player = PlayerCharacter::Get();
    Json result{{"ok", true},
                {"visible", screen.visible},
                {"watching", static_cast<uint32_t>(screen.watching)},
                {"seconds", screen.seconds},
                {"native_dead", player ? Json(player->IsDead()) : nullptr},
                {"cell", player && player->parentCell ? Json(player->parentCell->formID) : nullptr},
                {"position", player ? Json(player->position.Values()) : nullptr},
                {"bleedout", camera && camera->state ? Json(camera->state->id == TESCameraState::kBleedout) : nullptr},
                {"camera_target", camera ? Json(camera->cameraTarget) : nullptr},
                {"camera_state", camera && camera->state ? Json(static_cast<uint32_t>(camera->state->id)) : nullptr}};
    if (player && player->currentProcess)
    {
        const auto& process = *player->currentProcess;
        const auto* middle = process.middleProcess;
        const auto* controller = middle ? middle->charController : nullptr;
        result["process_level"] = process.processLevel;
        result["vertical_input"] =
            controller ? Json(bool(controller->flags & bhkCharacterController::kKeepVerticalInput)) : nullptr;
        result["health"] = player->GetActorValue(ActorValueInfo::kHealth);
        result["magicka"] = player->GetActorValue(ActorValueInfo::kMagicka);
        result["stamina"] = player->GetActorValue(ActorValueInfo::kStamina);
        result["hands"] = Json::array();
        for (const auto* item : process.equippedObject)
            result["hands"].push_back(item ? item->formID : 0);
        result["commands"] = Json::array();
        if (middle)
            for (const auto& entry : middle->commandedActors)
                result["commands"].push_back(entry.handle);
        result["active"] = Json::array();
        result["abilities"] = Json::array();
        for (const auto* effect : player->GetActiveEffects())
        {
            if (!effect->pSpell || (effect->uiFlags & 0x40000))
                continue;
            result["active"].push_back(effect->pSpell->formID);
            const auto* item = static_cast<const EffectItem*>(effect->pEffect);
            if (item && item->pEffectSetting && item->pEffectSetting->castType == MagicSystem::CONSTANT_EFFECT &&
                effect->pSpell->formType == FormType::Spell)
                result["abilities"].push_back(effect->pSpell->formID);
        }
    }
    if (!screen.visible)
        result["stage"] = "hidden";
    else
    {
        using enum Coop::RecoveryStage;
        switch (screen.stage)
        {
        case Waiting:
            result["stage"] = "waiting";
            break;
        case Wiped:
            result["stage"] = "wiped";
            break;
        case Fighting:
            result["stage"] = "fighting";
            break;
        case Counting:
            result["stage"] = "counting";
            break;
        case Returning:
            result["stage"] = "returning";
            break;
        }
    }
    return result;
}

Json Status()
{
    const auto view = Play::InventoryStatus();
    const auto totals = Play::Totals();
    Json game{{"cursor", Cursor()}};
    ReadTime(game);
    Play::ReadJoin(game);
    Play::ReadTraffic(game);
    game["personal_scripts"] = Diagnostics::ScriptSnapshot(Coop::Runtime::PersonalScriptStatus());
    game["unclassified_player_calls"] = UnclassifiedPlayerCalls();
    const auto moves = Coop::Native::ReadMoveIssues();
    game["script_moves"] = {{"unsupported_absolute", moves.absolute}, {"missing_marker", moves.marker},
                            {"stale_mover", moves.mover}, {"recalls", moves.recalls}};
    const auto failures = Coop::Native::ReadProviderFailures();
    game["holders"] = {{"loot_mismatches", Coop::Native::ReadLootMismatches()},
                       {"abandoned_training_deposits", failures.trainingDeposits},
                       {"abandoned_stock_returns", failures.stockReturns},
                       {"abandoned_script_transfers", failures.scriptTransfers}};
    const auto objects = Play::ReadObjects();
    game["objects"] = {{"records", objects.host.records},
                       {"pending_grants", objects.host.pendingGrants},
                       {"ignored_npc_moves", objects.host.ignoredMoves},
                       {"states_sent", objects.statesSent}};
    Json result{{"ok", true},
            {"pid", GetCurrentProcessId()},
            {"menus", OpenMenus()},
            {"frames", {{"frames", s_frames}}},
            {"game", std::move(game)},
            {"unverified_callers", Engine::UnverifiedCallers()},
            {"lock_order", LockOrderStatus()},
            {"copy_waits", Play::CopyWaitReport()},
            {"arrivals", ArrivalJournal()},
            {"clock_speed", ClockSpeed()},
            {"heartbeat_ms", Coop::WallMs()},
            {"boot", {{"command", s_files.BootCommand()}}},
            {"session",
             {{"request", s_session.request},
              {"state", s_session.state},
              {"port", s_session.port},
              {"active", Play::InSession()},
              {"error", s_session.error},
              {"transfer", Play::Installed()},
              {"save_refusals", SaveRefusals()},
              {"pending_deletions", Coop::Runtime::PendingDeletions()},
              {"world", view ? static_cast<uint64_t>(view->world) : 0},
              {"world_ready", Coop::Runtime::Ready()}}},
            {"line", {{"online", bool(view)}, {"sent", totals.SentBytes}, {"received", totals.ReceivedBytes},
                      {"connections", ConnectionRows()}}},
            {"player_id", view ? static_cast<uint32_t>(view->player) : 0},
            {"reload", ReloadStatus()}};
    if (Coop::Runtime::Ready())
    {
        ReadBaseline(result["game"]);
        result.update(ActorObservations());
        result["kill_camera"] = KillCamera();
    }
    return result;
}

Json Error(std::string_view aReason)
{
    return {{"ok", false}, {"error", aReason}};
}

Json VampireField(const Coop::CharacterSheet& aSheet, std::string_view aName, Coop::FieldKind aKind)
{
    const auto it = aSheet.personal.scripts.find(Coop::kVampireQuest);
    if (it != aSheet.personal.scripts.end())
        for (const auto& field : it->second.fields)
            if (field.script == "playervampirequestscript" && field.name == aName && field.kind == aKind)
                return aKind == Coop::FieldKind::ElapsedDays ? Json(std::bit_cast<float>(field.bits)) : Json(field.bits);
    return nullptr;
}

// Decode a party only on demand. The regular heartbeat must stay cheap.
Json SaveRecords()
{
    const auto records = Coop::Runtime::Saves().Archive().Open();
    Json characters = Json::array();
    if (records)
        for (const auto& character : records->characters)
            characters.push_back({{"id", static_cast<uint64_t>(character.id)},
                                  {"level", character.sheet ? character.sheet->level : 0},
                                  {"alive", character.alive},
                                  {"vampire_stage", character.sheet ? VampireField(*character.sheet, "::vampirestatus_var",
                                                                                  Coop::FieldKind::Integer)
                                                                    : Json(nullptr)},
                                  {"gold", Coop::CountItem(character.bag, Coop::kGold)}});
    return {{"ok", true},
            {"player", records ? static_cast<uint64_t>(records->player) : 0},
            {"characters", std::move(characters)}};
}

Json LogTrail(const Json& aRequest)
{
    const auto& ring = Diagnostics::PluginLog();
    const auto next = ring.Next();
    Json lines = Json::array();
    for (const auto& line : ring.Since(aRequest.value("since", uint64_t{})))
        lines.push_back({{"seq", line.Seq}, {"time_ms", line.TimeMs}, {"level", line.Level}, {"text", line.Text}});
    return {{"ok", true}, {"next", next}, {"lines", std::move(lines)}};
}

int64_t ExpectedCount(const Coop::InventoryView& aView, Coop::ItemId aBase)
{
    int64_t count = 0;
    for (const auto& [key, n] : aView.amounts)
        if (key.base == aBase)
            count += n;
    return count;
}

// Observe the native chest without opening it or registering it with the host. A menu can
// borrow the player's lists, so only compare carried counts before opening and after closing.
Json HolderStatus(uint32_t aForm, const Json& aRequest)
{
    const auto& named = aRequest.at("item");
    if (!named.is_number_unsigned())
        return Error("expected an unsigned item id");
    const Coop::ItemId item{named.get<uint64_t>()};
    const auto view = Play::InventoryStatus();
    const auto ports = Coop::Runtime::Ports();
    if (!view || !ports.holders)
        return Error("no session");
    if (Coop::IsCreated(aForm) || !Coop::IsFileForm(static_cast<uint64_t>(item)))
        return Error("expected a placed container and item base");
    const auto holder = ports.holders->Read({{Coop::SubjectId{aForm}}, aForm});
    if (holder && !holder->handle)
        return Error("no live container");
    Json result{{"ok", true}, {"held", nullptr}, {"carried", nullptr}, {"expected", ExpectedCount(*view, item)}};
    if (holder)
    {
        result["held"] = Coop::CountItem(holder->items, item);
        if (!Coop::Native::ReadingItems())
            result["carried"] = Coop::CountItem(Coop::Native::ReadBag(item), item);
    }
    return result;
}

Json PickupStatus(uint32_t aForm, const Json&)
{
    const Coop::SubjectId id{aForm};
    const auto view = Play::InventoryStatus();
    if (!view)
        return Error("no session");
    const auto seen = Coop::Native::InspectPlaced(id);
    const auto it = view->objects.find(id);
    Json result{{"ok", true},
                {"known", it != view->objects.end()},
                {"native_present", seen.inWorld ? Json(*seen.inWorld) : Json(nullptr)},
                {"held", seen.held == id},
                {"native_quantity", seen.stack ? Json(seen.stack->count) : Json(nullptr)},
                {"native_item", seen.stack ? Json(static_cast<uint64_t>(seen.stack->item.base)) : Json(nullptr)}};
    // A fresh cup may have no shared record before the first tap. Give the test a native baseline too.
    const auto* item = seen.stack ? &seen.stack->item : nullptr;
    if (it != view->objects.end())
    {
        result["present"] = it->second.present;
        result["holder"] = it->second.grip ? static_cast<uint32_t>(it->second.grip->writer) : 0;
        result["item"] = static_cast<uint64_t>(it->second.item.base);
        result["quantity"] = it->second.count;
        item = &it->second.item;
    }
    if (!item)
        return result;
    result["expected"] = view->CountStack(*item);
    result["expected_base"] = ExpectedCount(*view, item->base);
    result["carried"] = nullptr;
    result["carried_base"] = nullptr;
    if (!Coop::Native::ReadingItems())
    {
        const auto bag = Coop::Native::ReadBag(item->base);
        result["carried"] = Coop::CountStack(bag, *item);
        result["carried_base"] = Coop::CountItem(bag, item->base);
    }
    return result;
}

Json CarryStatus(uint32_t aForm, const Json& aRequest)
{
    auto row = PickupStatus(aForm, aRequest);
    if (row.value("ok", false))
        InspectCarry(row, Coop::SubjectId{aForm});
    return row;
}

Json Activate(uint32_t aForm, const Json&)
{
    auto* object = Cast<TESObjectREFR>(TESForm::GetById(aForm));
    if (!object || object->IsDeleted() || object->IsDisabled())
        return Error("no live reference");
    Hooks::PressReference(object, PlayerCharacter::Get(), 0, nullptr, 1, 0);
    return {{"ok", true}};
}

// Runs on the reference its request names.
template <Json (*Run)(uint32_t aForm, const Json& aRequest)> Json OnObject(const Json& aRequest)
{
    const auto& value = aRequest.at("object");
    if (!value.is_number_unsigned())
        return Error("expected an unsigned form id");
    const auto id = value.get<uint64_t>();
    if (!id || id > UINT32_MAX)
        return Error("invalid object");
    return Run(static_cast<uint32_t>(id), aRequest);
}

Json Console(const Json& aRequest)
{
    const auto line = aRequest.value("line", "");
    if (line.empty())
        return Error("expected a console line");
    return {{"ok", true}, {"output", ConsoleOutput::Run(line, aRequest.value("target", 0u))}};
}

Json Disconnect(const Json&)
{
    s_session.Disconnect();
    return {{"ok", true}};
}

Json LeaveSession(const Json& aRequest)
{
    return Play::InSession() ? Disconnect(aRequest) : Error("no active local session");
}

Json Reload(const Json&)
{
    const auto request = PROC_ADDRESS(GetModuleHandleW(L"SkyrimCoopLoader.dll"), SkyrimCoopLoader_RequestReload);
    if (!request)
        return Error("not loaded by SkyrimCoopLoader");
    request();
    return {{"ok", true}, {"reload", ReloadStatus()}};
}

Json HudLines(const Json&)
{
    uint64_t shown{};
    auto messages = HudMessages::Recent(shown);
    return {{"ok", true}, {"messages", std::move(messages)}, {"shown", shown}};
}

// The actor a request names, the player by default, while its equipment can change.
Actor* Wearer(const Json& aRequest)
{
    auto* actor = Cast<Actor>(TESForm::GetById(aRequest.value("actor", 0x14u)));
    return EquipManager::Get() && actor && !actor->IsDeleted() && !Coop::Native::ReadingItems() ? actor : nullptr;
}

Json UnequipAll(const Json& aRequest)
{
    auto* actor = Wearer(aRequest);
    if (!actor)
        return Error("actor or equipment unavailable");
    ENGINE_FUNCTION(removeAll, 38899);
    removeAll(EquipManager::Get(), actor);
    return {{"ok", true}};
}

// UnequipAll's 38899 leaves the equipped shout or power.
Json ClearVoice(const Json& aRequest)
{
    auto* actor = Wearer(aRequest);
    if (!actor || !actor->currentProcess)
        return Error("actor or equipment unavailable");
    ENGINE_FUNCTION(clearVoice, 38904);
    if (actor->equippedShout)
        clearVoice(EquipManager::Get(), actor, actor->equippedShout);
    return {{"ok", true}, {"cleared", !actor->equippedShout}};
}

Json CharacterStatus(const Json&)
{
    const auto read = Coop::ReadCharacter(Coop::Runtime::Saves().Player());
    if (!read.sheet)
        return Error(read.problem);
    const auto& sheet = *read.sheet;
    const auto* player = PlayerCharacter::Get();
    if (!player || !player->race)
        return Error("missing player race");
    auto spells = sheet.spells;
    std::ranges::sort(spells);
    const auto bag = Coop::Native::ReadBag();
    const auto worn = std::ranges::count_if(bag, [](const auto& row) { return row.first.worn || row.first.wornLeft; });
    return {{"ok", true},
            {"name", sheet.name},
            {"level", sheet.level},
            {"gold", Coop::CountItem(bag, Coop::kGold)},
            {"worn", worn},
            {"stacks", bag.size()},
            {"base_bytes", sheet.base.size()},
            {"base", Fingerprint(sheet.base)},
            {"skills", Fingerprint(Wire::ToBytes(sheet.skills))},
            {"race", player->race->formID},
            {"script_state_skips", Coop::Native::SkippedBodyState()},
            {"vampire_stage", VampireField(sheet, "::vampirestatus_var", Coop::FieldKind::Integer)},
            {"days_since_feed", VampireField(sheet, "::lastfeedtime_var", Coop::FieldKind::ElapsedDays)},
            {"player_is_vampire", sheet.personal.counters.contains(0xed06d)
                                      ? Json(sheet.personal.counters.at(0xed06d)) : Json(nullptr)},
            {"perks", sheet.perks},
            {"spells", spells},
            {"globals", sheet.personal.globals.size()},
            {"favorites", sheet.personal.favorites.size()},
            {"effects", sheet.personal.effects.size()},
            {"installed", Play::Installed()}};
}

// Before a join: no session starting or live (idle, or after a disconnect or a failed join).
Json LeaveOnCopy(const Json&)
{
    if (s_session.state != "idle" && s_session.state != "disconnected" && s_session.state != "failed")
        return Error("arm before joining");
    LeaveOnFirstCopy();
    return {{"ok", true}};
}

Json Mount(const Json& aRequest)
{
    const auto& subject = aRequest.at("subject");
    if (!subject.is_number_unsigned())
        return Error("expected an unsigned horse subject");
    return MountStatus(subject.get<uint64_t>());
}

Json Gait(const Json& aRequest)
{
    if (aRequest.value("reset", false))
        s_gait = {};
    const auto clips = Coop::Runtime::PendingClips();
    return {{"ok", true},
            {"actors", s_gait.Read(aRequest.value("seconds", 3.0))},
            {"clips", {{"pending", clips.pending}, {"detached", clips.detached}, {"oldest_ms", clips.oldestMs}}}};
}

int64_t FrameMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - s_firstFrame).count();
}

struct Verb
{
    std::string_view name;
    Json (*run)(const Json& aRequest);
};
// Answers the commands it knows.
using Family = std::optional<Json> (*)(std::string_view aCommand, const Json& aRequest);

// Before a world too, as at the main menu.
constexpr Verb kAnywhere[] = {
#if COOP_PROFILER
    {"perf", [](const Json& aRequest) { return Profiling::Perf(aRequest.value("window_ms", int64_t{60000})); }},
    {"sample", [](const Json& aRequest) { return Profiling::Sample(s_files.Directory(), aRequest); }},
    {"sample_result", [](const Json&) { return Profiling::SampleResult(); }},
#endif
    {"status", [](const Json&) { return Status(); }},
    {"heap", [](const Json&) -> Json {
         return {{"ok", true}, {"recording", HeapHistory::Recording()}, {"double_frees", HeapHistory::DoubleFrees()}};
     }},
    {"log_trail", LogTrail},
    {"console", Console},
    {"join_world", [](const Json& aRequest) { return s_session.JoinWorld(aRequest); }},
    {"disconnect", Disconnect},
    {"leave_session", LeaveSession},
    {"reload", Reload},
    // A guest at the main menu loads a save of its own from it.
    {"save_folder", [](const Json&) -> Json {
         return {{"ok", true}, {"path", BGSSaveLoadManager::SaveFilePath("SkyrimCoop").parent_path().string()}};
     }},
};
constexpr Family kFamiliesAnywhere[] = {SessionProbe, DiagnosticProbe, ControlFixture, MenuProbe, MenuCommand};

constexpr Verb kInWorld[] = {
    {"hud_messages", HudLines},
    {"screen", [](const Json&) { return ScreenStatus(); }},
    {"sky", [](const Json& aRequest) { return ReadSky(aRequest.value("region", 0u)); }},
    {"dialogue", [](const Json&) { return DialogueStatus(s_frames); }},
    {"package_condition", [](const Json& aRequest) { return PackageCondition(aRequest.at("actor").get<uint32_t>()); }},
    {"follower_status", [](const Json& aRequest) { return FollowerStatus(aRequest.at("actor").get<uint32_t>()); }},
    {"dialogue_trace", [](const Json&) { return TakeDialogueTrace(); }},
    {"force_greet", [](const Json& aRequest) -> Json {
         return {{"ok", true}, {"started", ForceGreet(aRequest.value("actor", 0u))}};
     }},
    {"save_records", [](const Json&) { return SaveRecords(); }},
    {"unequip_all", UnequipAll},
    {"clear_voice", ClearVoice},
    {"character", CharacterStatus},
    {"leave_on_copy", LeaveOnCopy},
    {"retirement", [](const Json& aRequest) { return Departure(aRequest, s_frames); }},
    {"mount_status", Mount},
    {"death_status", [](const Json&) { return DeathStatus(); }},
    {"quest_status", QuestStatus},
    {"pair_status", PairStatus},
    {"population", [](const Json&) { return Population(s_frames, FrameMs()); }},
    {"gait", Gait},
    {"activate", OnObject<Activate>},
    {"pickup_status", OnObject<PickupStatus>},
    {"carry_status", OnObject<CarryStatus>},
    {"holder_status", OnObject<HolderStatus>},
};
constexpr Family kFamiliesInWorld[] = {WakeWatch, ClipProbe, StoryProbes, QuestFixture, ActorFixture, BaselineFixture,
                                       BodyFixture, WorldFixture, DialogueFixture, GraphFixture, CrimeFixture,
                                       ItemFixture, ScriptFixture};

std::optional<Json> Answer(std::span<const Verb> aVerbs, std::span<const Family> aFamilies, std::string_view aCommand,
                           const Json& aRequest)
{
    if (const auto verb = std::ranges::find(aVerbs, aCommand, &Verb::name); verb != aVerbs.end())
        return verb->run(aRequest);
    for (const auto family : aFamilies)
        if (auto reply = family(aCommand, aRequest))
            return reply;
    return {};
}

Json Command(const Json& aRequest)
{
    if (!aRequest.is_object())
        return Error("expected a JSON object");
    const std::string command = aRequest.value("cmd", "");
    if (auto reply = Answer(kAnywhere, kFamiliesAnywhere, command, aRequest))
        return std::move(*reply);
    if (!Coop::Runtime::Ready())
        return Error("not in the world yet");
    if (auto reply = Answer(kInWorld, kFamiliesInWorld, command, aRequest))
        return std::move(*reply);
    return Error("unsupported command in the handler rewrite");
}

std::string Dispatch(const std::string& aLine)
{
    return DumpCommandReply(aLine, Command);
}
} // namespace

void Configure(const std::filesystem::path& acPluginDirectory)
{
    s_files.Configure(acPluginDirectory);
    ConsoleOutput::Connect();
    Ui::g_layoutObserver.store(&ObserveControlUi);
    Hooks::g_hudObserver.store(&HudMessages::Shown);
    Hooks::SetHandoff(&CoopReload::HandOff, &CoopReload::TakeHandoff, &CoopReload::ReleaseHookSpace);
}

void Poll()
{
    if (!s_frames++)
        s_firstFrame = Clock::now();
    if (Coop::Runtime::Ready())
    {
        PollGraphFixture();
        PollClipProbe();
        PollWakeWatch();
    }
    else
    {
        StopClipProbe();
        StopWakeWatch();
        StopGraphFixture();
    }
    {
        const DiagnosticFrame frame;
        if (Play::Active())
            Play::BetweenFrames();
        else
            Coop::Runtime::OnlineFrame();
    }
    if (s_files.Directory().empty())
        return;
    if (SawFirstCopy(s_frames))
        s_session.Disconnect();
    PollPairStatus();
    PollControls();
    PollBodyFixture(Play::CurrentMotion());
    s_gait.Poll();
    ObserveDialogue();
    if (!s_started)
    {
        s_started = true;
        if (!s_commands->Start(s_files.Directory().string(), &Dispatch))
            spdlog::warn("Harness socket unavailable");
    }
    s_commands->Poll();
    const auto now = Clock::now();
    if (now < s_nextPoll)
        return;
    s_nextPoll = now + std::chrono::milliseconds(250);
    s_files.PollBootCommand();
    s_session.Poll(s_files.Directory(), now);
    // The fallback when the socket does not answer, stale after 3 s (game.py): at most 1% of the time where it is dear.
    if (now < s_nextStatus)
        return;
    s_files.WriteStatus(Status().dump(-1, ' ', false, Json::error_handler_t::replace));
    s_nextStatus = now + std::min<Clock::duration>((Clock::now() - now) * 100, std::chrono::seconds(2));
}

const char* PrepareUnload()
{
    // A test may have deliberately suspended the job we need to drain.
    ReleaseClipJob();
    if (!Scripts::CallsReleased())
        return "Papyrus callbacks";
    if (!Play::Finish())
        return "local departure or report export";
    // Keep this last. Success retires the overlay and character hooks on this frame.
    return Coop::Runtime::PrepareUnload();
}

void Shutdown()
{
    StopClipProbe();
    StopWakeWatch();
    StopScriptFixture();
    StopGraphFixture();
    StopQuestStatus();
    StopStoryProbes();
    StopPairStatus();
    Ui::g_layoutObserver.store(nullptr);
    StopControls();
    StopBodyFixture();
    ObserveSession(nullptr);
    s_commands->Stop();
    Hooks::g_hudObserver.store(nullptr);
#if COOP_PROFILER
    Profiling::StopSampler();
#endif
}
} // namespace TestHarness

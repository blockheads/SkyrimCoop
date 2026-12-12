#include <AI/AIProcess.h>
#include <AI/Movement/PlayerControls.h>
#include <Diagnostics/Snapshot.h>
#include <Havok/bhkCharacterController.h>
#include <Magic/ActorMagicCaster.h>
#include <Misc/MiddleProcess.h>
#include <Misc/SubtitleManager.h>
#include <PlayerCharacter.h>
#include <TestHarness/Play/ActorFixture.h>
#include <TestHarness/Play/LocalPlay.h>
#include <Utils.h>
#include <array>
#include <chrono>
#include <string>

namespace TestHarness
{
namespace
{
using Json = nlohmann::json;

// A short draw can start and finish between two status writes.
struct EquipWatch
{
    bool drawing{}, sheathing{};
    uint32_t starts{};
};
EquipWatch s_equip;

bool GraphFlag(Actor& aActor, BSFixedString& aName)
{
    bool value{};
    return EngineVirtual(aActor.animationGraphHolder).GetVariableBool(&aName, &value) && value;
}

Json Player(const PlayerCharacter& aPlayer, const Json& aRow)
{
    const auto* process = aPlayer.currentProcess;
    const auto* middle = process ? process->middleProcess : nullptr;
    const auto* controller = middle ? middle->charController : nullptr;
    const auto* controls = PlayerControls::GetInstance();
    std::array<int32_t, 4> states{};
    for (size_t i = 0; i < states.size(); ++i)
        states[i] = aPlayer.casters[i] ? static_cast<int32_t>(aPlayer.casters[i]->eState) : -1;

    auto player = aRow.at("placement");
    player.update({{"equipped", aRow.at("equipment")},
                   {"health", aRow.at("values").at("health")},
                   {"weapon_drawn", aRow.at("state").at("weapon_drawn")},
                   {"casting", aRow.at("state").at("casting")},
                   {"selected_power", aPlayer.equippedShout ? aPlayer.equippedShout->formID : 0},
                   {"caster_states", states},
                   {"equipping", s_equip.drawing},
                   {"unequipping", s_equip.sheathing},
                   {"equip_animations", s_equip.starts},
                   {"character_state", controller ? controller->state : -1},
                   {"grabbed", TESObjectREFR::FormIdByHandle(aPlayer.grabbedObject)},
                   {"always_run", controls && controls->Data.bRunning},
                   {"loaded_actors", Json::array()},
                   {"local_actors", Json::object()}});
    return player;
}

Json Others(const Json& aWorld, Json& aPlayer)
{
    using namespace std::chrono;
    const auto now = duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
    auto copies = Json::object();
    for (const auto& [form, row] : aWorld.items())
    {
        if (form == "20")
            continue;
        const auto& where = row.at("placement");
        const auto& state = row.at("state");
        Json actor{{"session_id", row.at("mod").at("session_id")},
                   {"identity", row.at("identity")},
                   {"dead", state.at("dead")},
                   {"health", row.at("values").at("health")}};
        aPlayer["loaded_actors"].push_back(static_cast<uint32_t>(std::stoul(form)));
        if (row.at("role") == "copy")
        {
            actor.update({{"observed_ms", now},
                          {"actual", where.at("position")},
                          {"rotation", where.at("rotation")},
                          {"has_3d", where.at("has_3d")},
                          {"equipped", row.at("equipment")},
                          {"other_player", row.at("player")},
                          {"weapon_drawn", state.at("weapon_drawn")},
                          {"casting", state.at("casting")}});
            copies[form] = std::move(actor);
        }
        else
        {
            actor["position"] = where.at("position");
            aPlayer["local_actors"][form] = std::move(actor);
        }
    }
    return copies;
}
} // namespace

void PollActorFixture(bool aLoaded)
{
    auto* player = aLoaded ? PlayerCharacter::Get() : nullptr;
    if (!player || player->IsStillLoading() || !player->GetNiNode())
    {
        s_equip = {};
        return;
    }
    static BSFixedString s_draw("IsEquipping"), s_sheathe("IsUnequipping");
    const bool drawing = GraphFlag(*player, s_draw);
    const bool sheathing = GraphFlag(*player, s_sheathe);
    if ((drawing || sheathing) && !s_equip.drawing && !s_equip.sheathing)
        ++s_equip.starts;
    s_equip.drawing = drawing;
    s_equip.sheathing = sheathing;
}

Json ActorObservations()
{
    auto world = Diagnostics::WorldSnapshot(Coop::LocalPlay::ActorStatus().get(), Diagnostics::ActorRead::Gameplay);
    Json result{{"player", nullptr}, {"actors", Json::object()}};
    const auto* player = PlayerCharacter::Get();
    if (player && world.contains("20") && world.at("20").at("placement").at("has_3d").get<bool>())
    {
        result["player"] = Player(*player, world.at("20"));
        result["actors"] = Others(world, result["player"]);
    }
    const auto* subtitles = SubtitleManager::Get();
    result["subtitle_on_screen"] = subtitles ? TESObjectREFR::FormIdByHandle(subtitles->currentSpeakerHandle) : 0;
    result["world"] = std::move(world);
    return result;
}
} // namespace TestHarness

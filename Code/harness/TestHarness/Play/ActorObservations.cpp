#include <AI/Movement/PlayerControls.h>
#include <Diagnostics/Snapshot.h>
#include <Interface/Menus/HUDMenu.h>
#include <Interface/UI.h>
#include <Magic/ActorMagicCaster.h>
#include <Misc/SubtitleManager.h>
#include <PlayerCharacter.h>
#include <TestHarness/Play/ActorFixture.h>
#include <TestHarness/Play/ControlFixture.h>
#include <TestHarness/Play/LocalPlay.h>
#include <Utils.h>
#include <VersionDb.h>
#include <array>
#include <chrono>
#include <string>

namespace TestHarness
{
namespace
{
using Json = nlohmann::json;

// EnemyHealth can refuse a queued show message (52844). Read the accepted target.
Json HealthBarTarget()
{
    auto* ui = UI::Get();
    const auto* hud = ui ? static_cast<HUDMenu*>(ui->FindMenuByName("HUD Menu")) : nullptr;
    if (!hud || !hud->objects.data)
        return nullptr;

    POINTER_SKYRIMSE(void, enemyHealthVtable, 215382);
    const auto* vtable = enemyHealthVtable.Get();
    for (const auto* object : hud->objects)
    {
        if (!object || !vtable || object->vtable != vtable)
            continue;
        const auto* meter = static_cast<const EnemyHealth*>(object);
        return meter->mode ? TESObjectREFR::FormIdByHandle(meter->handle) : 0;
    }
    return nullptr;
}

Json Player(const PlayerCharacter& aPlayer, const Json& aRow)
{
    const auto* controls = PlayerControls::GetInstance();
    std::array<int32_t, 4> states{};
    for (size_t i = 0; i < states.size(); ++i)
        states[i] = aPlayer.casters[i] ? static_cast<int32_t>(aPlayer.casters[i]->eState) : -1;

    auto player = aRow.at("placement");
    player.update({{"equipped", aRow.at("equipment")},
                   {"health", aRow.at("values").at("health")},
                   {"enemy_health_target", HealthBarTarget()},
                   {"weapon_drawn", aRow.at("state").at("weapon_drawn")},
                   {"casting", aRow.at("state").at("casting")},
                   {"selected_power", aPlayer.equippedShout ? aPlayer.equippedShout->formID : 0},
                   {"caster_states", states},
                   {"always_run", controls && controls->Data.bRunning},
                   {"loaded_actors", Json::array()},
                   {"local_actors", Json::object()}});
    ReadControls(player);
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

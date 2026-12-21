#include <Forms/TESObjectCELL.h>
#include <Forms/TESWeather.h>
#include <Misc/BSFixedString.h>
#include <NetImmerse/NiCamera.h>
#include <NetImmerse/NiNode.h>
#include <Play/Runtime.h>
#include <PlayerCharacter.h>
#include <Sky/Sky.h>
#include <TES.h>
#include <TestHarness/Play/BodyControl.h>
#include <TestHarness/Play/BodyParts.h>
#include <TestHarness/Play/Time.h>
#include <TimeManager.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <cmath>
#include <compare>
#include <deque>
#include <game/Game.h>
#include <map>
#include <optional>
#include <vector>

namespace TestHarness::Bodies
{
namespace
{
Json Describe(const JitterPath& aPath)
{
    return {{"path", aPath.path}, {"net", aPath.Net()}, {"reversals", aPath.reversals}, {"biggest", aPath.biggest}};
}

struct Step
{
    uint32_t frame{};
    Point at{};
    float distance{};
    bool hidden{};
    std::optional<Coop::ActorSample> latest;
    // What a player sees: the drawn root, its distance from the camera and whether it was in the view.
    Point root{};
    float camera{};
    bool seen{};
};

struct Watched
{
    JitterPath place, root, pelvis, heading;
    ReversalWindow window;
    StandingTravel travel;
    uint32_t frames{}, furniture{}, reversals{}, form{};
    float furniturePath{}, furnitureBack{};
    bool copy{}, player{};
    std::deque<Step> race;
    uint32_t after{};

    void Observe(Actor& aActor, NiNode& aRoot, uint32_t aFrame, const Coop::Motion* apMotion, const Coop::ActorKey* apKey,
                 const std::optional<Point>& aCamera)
    {
        // A copy's first-frame wait hides its new root (Entry::Hold).
        const bool hidden = (aRoot.flags & NiAVObject::kHidden) != 0;
        ++frames;
        const float before = place.path;
        const auto turns = place.reversals;
        const auto at = Coordinates(aActor.position);
        const float moved = place.Add(at);
        if (place.reversals != turns)
            window.Add(aFrame, place.lastBack);
        if (aActor.actorState.GetSitSleepState())
        {
            ++furniture;
            furniturePath += place.path - before;
            reversals += place.reversals - turns;
            furnitureBack += place.lastBack;
        }
        const auto cell = aActor.parentCell ? aActor.parentCell->formID : 0;
        const auto waited = travel.hidden;
        const float distance = travel.See(aFrame, cell, at, !aActor.LiesInRagdoll() && !aActor.IsDead(), hidden,
                                          reinterpret_cast<uintptr_t>(&aRoot));
        const bool drawn = travel.hidden == waited;
        // Eight frames before the first jump and 24 from it. Save values only, including the owner's
        // latest sample when available. It may be newer than the pose being played.
        if (after < 24)
        {
            Step step{aFrame, place.last, drawn ? distance : moved, !drawn};
            step.root = Coordinates(aRoot.world.translate);
            if (aCamera)
                step.camera = std::hypot(step.root[0] - (*aCamera)[0], step.root[1] - (*aCamera)[1],
                                         step.root[2] - (*aCamera)[2]);
            step.seen = (aActor.flags1 & (1u << 21)) != 0;
            if (apMotion && apKey)
                if (const auto* state = apMotion->Current(apKey->body.actor); state && state->latest.body == apKey->body)
                    step.latest = state->latest;
            race.push_back(step);
            if (travel.warps)
                ++after;
            else if (race.size() > 8)
                race.pop_front();
        }
        root.Add(Coordinates(aRoot.world.translate));
        static const BSFixedString name("NPC Pelvis [Pelv]");
        if (const auto* node = aRoot.GetByName(name))
        {
            const auto& p = node->world.translate;
            pelvis.Add({p.x - root.last[0], p.y - root.last[1], p.z - root.last[2]});
        }
        heading.Add({glm::degrees(aActor.rotation.z), 0, 0});
    }

    [[nodiscard]] Json Write() const
    {
        auto path = Json::array();
        for (const auto& step : race)
        {
            Json frame{{"frame", step.frame}, {"at", step.at}, {"step", step.distance}};
            if (step.hidden)
                frame["hidden"] = true;
            frame["root"] = step.root;
            frame["camera"] = step.camera;
            frame["seen"] = step.seen;
            if (const auto& sample = step.latest)
            {
                const auto& p = sample->place;
                frame["latest"] = {{"tick", sample->tick}, {"position", {p.x, p.y, p.z}}, {"grounded", p.grounded}};
            }
            path.push_back(std::move(frame));
        }
        return {{"copy", copy}, {"player", player}, {"frames", frames}, {"place", Describe(place)}, {"root", Describe(root)},
                {"pelvis", Describe(pelvis)}, {"heading", Describe(heading)}, {"warps", travel.warps}, {"sweep", travel.sweep}, {"hidden", travel.hidden},
                {"cell_changes", travel.changes}, {"cell_frames", travel.cellFrames}, {"race", std::move(path)},
                {"furniture", furniture}, {"furniture_path", furniturePath}, {"furniture_reversals", reversals},
                {"most_reversals_60", window.most}, {"furniture_backtrack", furnitureBack},
                {"most_backtrack_60", window.mostUnits}};
    }
};

// A player copy can change native registrations during travel. A recycled form can also
// represent a different actor. Follow a published life or, for a local actor, its handle.
struct Identity
{
    Coop::WorldId world{};
    Coop::SubjectId subject{};
    Coop::LifeId life{};
    uint32_t handle{};
    auto operator<=>(const Identity&) const = default;
};

struct Watch
{
    std::map<Identity, Watched> actors;
    JitterPath player, camera;
    uint32_t frames{}, hourBack{}, speedChanges{}, weatherChanges{};
    float hour{-1.f}, biggestHourBack{}, speed{-1.f};
    uint32_t weather{};
    bool running{}, full{};
};
Watch s_watch;
} // namespace

void PollJitter(const Coop::Motion* apMotion)
{
    if (!s_watch.running)
        return;
    ++s_watch.frames;
    if (const auto* time = TimeData::Get(); time && time->GameHour)
    {
        const float hour = time->GameHour->f;
        const float back = s_watch.hour - hour;
        if (back > 0 && back < 12)
        {
            ++s_watch.hourBack;
            s_watch.biggestHourBack = std::max(s_watch.biggestHourBack, back);
        }
        s_watch.hour = hour;
    }
    const auto speed = ClockSpeed();
    if (s_watch.speed >= 0 && s_watch.speed != speed)
        ++s_watch.speedChanges;
    s_watch.speed = speed;
    if (const auto* sky = Sky::Get())
    {
        const auto* current = sky->GetWeather();
        const auto weather = current ? current->formID : 0u;
        if (s_watch.weather && weather != s_watch.weather)
            ++s_watch.weatherChanges;
        s_watch.weather = weather;
    }
    s_watch.player.Add(Coordinates(PlayerCharacter::Get()->position));
    std::optional<Point> eye;
    if (const auto* camera = NiCamera::WorldRoot())
    {
        eye = Coordinates(camera->world.translate);
        s_watch.camera.Add(*eye);
    }

    const auto* lists = ProcessLists::Get();
    if (!lists || !lists->highActorHandleArray.data)
        return;
    const auto& high = lists->highActorHandleArray;
    const std::vector<uint32_t> handles(high.data, high.data + high.length);
    const auto* copies = static_cast<const Coop::Native::ActorCopies*>(Coop::Runtime::Ports().copies);
    for (const auto handle : handles)
    {
        const Coop::Native::Reference ref(handle);
        auto* actor = ref.Get();
        auto* root = actor ? actor->GetNiNode() : nullptr;
        if (!root)
            continue;
        const auto key = copies->Key(actor);
        const Identity id = key ? Identity{key->world, key->body.actor, key->body.life} : Identity{.handle = handle};
        if (s_watch.actors.size() >= 1024 && !s_watch.actors.contains(id))
        {
            s_watch.full = true;
            continue;
        }
        auto& row = s_watch.actors[id];
        if (row.travel.lastFrame == s_watch.frames)
            continue;
        row.form = actor->formID;
        row.copy = key.has_value();
        row.player = copies->PlayerCopy(actor);
        row.Observe(*actor, *root, s_watch.frames, apMotion, key ? &*key : nullptr, eye);
    }
}

Json Jitter(const Json& aRequest)
{
    const auto stop = aRequest.value("stop", false);
    if (aRequest.value("start", false))
    {
        s_watch = {};
        s_watch.running = true;
    }
    if (!s_watch.running && !s_watch.frames)
        return Error("start jitter first");
    if (stop)
        s_watch.running = false;
    std::map<uint32_t, const Watched*> latest;
    for (const auto& [id, actor] : s_watch.actors)
    {
        auto& row = latest[actor.form];
        if (!row || row->travel.lastFrame < actor.travel.lastFrame)
            row = &actor;
    }
    auto actors = Json::object();
    for (const auto& [form, row] : latest)
        actors[std::to_string(form)] = row->Write();
    auto result = s_watch.full ? Error("jitter actor limit reached") : Json{{"ok", true}};
    result.update({{"frames", s_watch.frames}, {"hour_back", s_watch.hourBack}, {"biggest_hour_back", s_watch.biggestHourBack},
                   {"speed_changes", s_watch.speedChanges}, {"weather_changes", s_watch.weatherChanges},
                   {"player", Describe(s_watch.player)}, {"camera", Describe(s_watch.camera)}});
    result["actors"] = std::move(actors);
    return result;
}

void StopJitter()
{
    s_watch = {};
}
} // namespace TestHarness::Bodies

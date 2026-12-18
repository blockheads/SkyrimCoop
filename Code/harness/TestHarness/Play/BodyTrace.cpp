#include <Camera/PlayerCamera.h>
#include <Havok/Ragdoll.h>
#include <Havok/bhkCharacterController.h>
#include <Misc/BSFixedString.h>
#include <NetImmerse/NiNode.h>
#include <Play/Runtime.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <TestHarness/Play/BodyParts.h>
#include <TestHarness/Play/LocalPlay.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Inventory/PlacedItems.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <map>
#include <core/rules/NpcSubject.h>
#include <game/Game.h>
#include <inventory/InventoryTypes.h>
#include <set>
#include <utility>
#include <vector>

namespace TestHarness::Bodies
{
namespace
{
struct Track
{
    Coop::PlayerId writer{};
    Coop::ActionId action{};
    uint64_t tick{};
    bool rest{};

    [[nodiscard]] Json Write() const
    {
        return {{"writer", static_cast<uint32_t>(writer)}, {"action", static_cast<uint64_t>(action)}, {"tick", tick}, {"rest", rest}};
    }
};

struct Frame
{
    int64_t time{};
    uint32_t form{}, flags{};
    Point root{}, position{};
    std::vector<Part> bodies;
    bool actor{}, dead{}, ragdolled{};
    uint8_t knock{}, life{};
    float angle{};
    std::optional<Point> pelvis, head;
    std::optional<int32_t> controller;
    std::optional<uint32_t> camera;
    Point stepVelocity{};

    Coop::BodyId id;
    Coop::WorldId world{};
    Coop::PlayerId here{}, owner{};
    uint64_t registration{};
    std::optional<Coop::MotionState> movement;
    std::optional<Track> physics;
    std::optional<Point> firstPart;
    Coop::BodyPhase phase{};
    Coop::ActorLife dragger;
    std::optional<Coop::Grip> grip;
    std::optional<uint64_t> playback;
    // Writes the adapter carried out on this body since its last row, by BodyWrite.
    std::array<uint16_t, 5> writes{};

    [[nodiscard]] Json Write() const;
};

std::set<uint32_t> s_watched;
std::map<uint32_t, std::array<uint16_t, 5>> s_writes;
// Every reference a write reached, kept for the running game only (a party load builds a new one).
std::set<uint32_t> s_written;
const void* s_writtenIn{};
std::vector<Frame> s_frames;
size_t s_parts{}, s_dropped{};

Json Frame::Write() const
{
    auto parts = Json::array();
    // RagdollTrace treats each non-null entry as simulated when measuring bone drift.
    for (const auto& part : bodies)
        parts.push_back(actor && !part.inWorld ? Json(nullptr) : part.Write(true));
    Json row{{"t", time}, {"id", form}, {"position_3d", root}, {"flags_3d", flags}, {"position", position}, {"bodies", std::move(parts)}};
    if (actor)
    {
        row["pelvis"] = pelvis ? Json(*pelvis) : Json(nullptr);
        row["head"] = head ? Json(*head) : Json(nullptr);
        row["angle"] = angle;
        row["dead"] = dead;
        row["ragdolled"] = ragdolled;
        row["knock"] = knock;
        row["life"] = life;
        if (camera)
            row["camera"] = *camera;
        if (controller)
            row["controller"] = {{"state", *controller}, {"step_velocity", stepVelocity}};
    }
    if (world != Coop::WorldId{})
    {
        row["world"] = static_cast<uint64_t>(world);
        row["here"] = static_cast<uint32_t>(here);
    }
    if (id.subject != Coop::SubjectId{})
        row["subject"] = static_cast<uint64_t>(id.subject);
    if (owner != Coop::PlayerId{})
    {
        row["owner"] = static_cast<uint32_t>(owner);
        row["copy"] = owner != here;
        row["actor_life"] = static_cast<uint32_t>(id.life);
        if (registration)
            row["registration"] = registration;
    }
    if (playback)
        row["playback"] = *playback;
    if (movement)
    {
        const auto& sample = movement->latest;
        const auto& place = sample.place;
        auto motion = Track{movement->writer, sample.action, sample.tick, movement->resting}.Write();
        motion["position"] = {place.x, place.y, place.z};
        motion["grounded"] = place.grounded;
        motion["lying"] = place.lying;
        if (movement->driver != Coop::ActorLife{})
            motion["driver"] = static_cast<uint64_t>(movement->driver.actor);
        row["movement"] = std::move(motion);
    }
    if (physics)
    {
        auto body = physics->Write();
        body["phase"] = static_cast<unsigned>(phase);
        if (firstPart)
            body["first_part"] = *firstPart;
        if (dragger != Coop::ActorLife{})
            body["dragger"] = static_cast<uint64_t>(dragger.actor);
        row["physics"] = std::move(body);
    }
    if (std::ranges::any_of(writes, [](auto aCount) { return aCount != 0; }))
    {
        Json counts;
        for (const auto& [kind, name] : {std::pair{Coop::BodyWrite::Steer, "steer"}, std::pair{Coop::BodyWrite::Place, "place"},
                                         std::pair{Coop::BodyWrite::Sleep, "sleep"}, std::pair{Coop::BodyWrite::PlaceAsleep, "place_asleep"}})
            if (const auto count = writes[static_cast<size_t>(kind)])
                counts[name] = count;
        row["writes"] = std::move(counts);
    }
    if (grip)
        row["grip"] = {{"writer", static_cast<uint32_t>(grip->writer)}, {"action", static_cast<uint64_t>(grip->action)}};
    return row;
}

std::optional<Point> Bone(NiNode& aRoot, const BSFixedString& aName)
{
    if (const auto* node = aRoot.GetByName(aName))
        return Coordinates(node->world.translate);
    return {};
}

void ReadActor(Frame& aFrame, Actor& aActor, NiNode& aRoot, const Coop::CopyView* apView, const Coop::Motion* apMotion)
{
    static const BSFixedString pelvis("NPC Pelvis [Pelv]"), head("NPC Head [Head]");
    aFrame.actor = true;
    aFrame.angle = aActor.rotation.z;
    aFrame.pelvis = Bone(aRoot, pelvis);
    aFrame.head = Bone(aRoot, head);
    aFrame.dead = aActor.IsDead();
    aFrame.ragdolled = aActor.IsInRagdollState();
    aFrame.knock = aActor.actorState.GetKnockState();
    aFrame.life = ActorState::LifeStateOf(aActor.actorState.flags1);
    if (auto* camera = PlayerCamera::Get(); camera && camera->state)
        aFrame.camera = camera->state->id;
    if (const auto* capsule = Controller(aActor))
    {
        aFrame.controller = capsule->state;
        for (size_t i = 0; i < 3; ++i)
            aFrame.stepVelocity[i] = capsule->outVelocity[i] * cHavokToGame;
    }
    if (!apView)
        return;

    // The host's NPC number can differ from the guest's. Resolve the actual native registration first.
    const auto* copies = static_cast<const Coop::Native::ActorCopies*>(Coop::Runtime::Ports().copies);
    const auto key = copies->Key(&aActor);
    const bool local = &aActor == PlayerCharacter::Get();
    auto subject = Coop::NpcSubject(aActor.formID);
    if (local)
        subject = apView->local.actor;
    else if (key)
        subject = key->body.actor;
    const auto it = apView->actors.find(subject);
    if (it == apView->actors.end())
        return;
    const auto& row = it->second;
    const auto life = row.record.actor.body;
    if (local && life != apView->local)
        return;
    if (key ? row.binding != key : row.record.owner != apView->here)
        return;
    aFrame.id = {subject, life.life};
    aFrame.owner = row.record.owner;
    if (key)
        aFrame.registration = key->registration;
    if (const auto* state = apMotion ? apMotion->Current(subject) : nullptr; state && state->latest.body == life)
        aFrame.movement = *state;
}

void ReadObject(Frame& aFrame, const TESObjectREFR& aObject, const Coop::InventoryView* apItems)
{
    const auto subject = aObject.IsTemporary() ? Coop::Native::PlacedId(&aObject) : std::optional{Coop::SubjectId{aObject.formID}};
    if (!subject)
        return;
    aFrame.id.subject = *subject;
    if (apItems && apItems->world == aFrame.world)
        if (const auto it = apItems->objects.find(*subject); it != apItems->objects.end())
            aFrame.grip = it->second.grip;
}
} // namespace

void PollTrace(const Coop::Motion* apMotion)
{
    if (s_watched.empty())
        return;
    // Both games use the same wall clock. Give all bodies in this frame the same timestamp.
    const auto now = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    const auto view = Coop::LocalPlay::ActorStatus();
    const auto items = Coop::LocalPlay::InventoryStatus();
    for (const auto id : s_watched)
    {
        auto* ref = Reference(id);
        auto* root = ref ? ref->GetNiNode() : nullptr;
        if (!root)
            continue;
        auto* actor = Cast<Actor>(ref);
        const auto parts = actor ? RagdollBodiesOf(*actor) : RigidBodiesOf(*root);
        if (s_frames.size() >= 8192 || s_parts + parts.size() > 32768)
        {
            ++s_dropped;
            continue;
        }
        auto& frame = s_frames.emplace_back();
        frame.time = now;
        frame.form = id;
        frame.position = Coordinates(ref->position);
        frame.root = Coordinates(root->world.translate);
        frame.flags = root->flags;
        if (const auto it = s_writes.find(id); it != s_writes.end())
            frame.writes = std::exchange(it->second, {});
        frame.bodies.reserve(parts.size());
        for (const auto* part : parts)
            frame.bodies.push_back(ReadPart(part, actor != nullptr));
        s_parts += parts.size();
        if (view)
        {
            frame.world = view->world;
            frame.here = view->here;
        }
        if (apMotion)
            frame.playback = apMotion->Playback();
        if (actor)
            ReadActor(frame, *actor, *root, view.get(), apMotion);
        else
            ReadObject(frame, *ref, items.get());
        if (frame.id.subject == Coop::SubjectId{})
            continue;
        if (const auto track = Coop::LocalPlay::ReadBody(frame.id))
        {
            frame.physics = Track{track->writer, track->latest.action, track->latest.tick, track->resting};
            frame.phase = track->latest.phase;
            frame.dragger = track->dragger;
            if (!track->latest.parts.empty())
            {
                const auto& p = track->latest.parts.front().position;
                frame.firstPart = Point{p.x, p.y, p.z};
            }
        }
    }
}

Json Trace(const Json& aRequest)
{
    if (aRequest.value("stop", false))
    {
        s_watched.clear();
        s_writes.clear();
    }
    else if (aRequest.contains("refs"))
    {
        const auto& refs = aRequest["refs"];
        if (!refs.is_array() || refs.empty())
            return Error("expected a list of reference IDs");
        auto watched = s_watched;
        for (const auto& ref : refs)
        {
            const auto id = Number(ref);
            if (!id)
                return Error("invalid trace reference");
            watched.insert(id);
            if (watched.size() > 128)
                return Error("too many trace references");
        }
        s_watched = std::move(watched);
    }
    auto entries = Json::array();
    for (const auto& frame : s_frames)
        entries.push_back(frame.Write());
    s_frames.clear();
    s_parts = 0;
    auto reply = s_dropped ? Error("body trace full, drain more often") : Json{{"ok", true}};
    reply["dropped"] = std::exchange(s_dropped, 0);
    reply["entries"] = std::move(entries);
    return reply;
}

void ObserveWrite(uint32_t aForm, Coop::BodyWrite aWrite)
{
    const auto kind = static_cast<size_t>(aWrite);
    if (kind == 0 || kind >= 5)
        return;
    if (const auto* game = Coop::LocalPlay::PlayingGame(); game != s_writtenIn)
    {
        s_written.clear();
        s_writtenIn = game;
    }
    s_written.insert(aForm);
    if (!s_watched.contains(aForm))
        return;
    auto& count = s_writes[aForm][kind];
    count = static_cast<uint16_t>(std::min<uint32_t>(count + 1u, UINT16_MAX));
}

bool Written(uint32_t aForm)
{
    return s_writtenIn && s_writtenIn == Coop::LocalPlay::PlayingGame() && s_written.contains(aForm);
}

void StopTrace()
{
    s_watched.clear();
    s_writes.clear();
    s_frames.clear();
    s_dropped = s_parts = 0;
}
} // namespace TestHarness::Bodies

#pragma once
#include <catch2/catch.hpp>
#include <functional>
#include <set>
#include <game/Game.h>
#include <world/WorldPort.h>
#include <world/rules/State.h>

namespace Coop::Tests
{
struct FakeWorld final : WorldPort
{
    std::map<uint32_t, VisualAnchor> anchors;
    std::vector<VisualCue> playing;
    std::vector<WorldVisual> draws;
    std::vector<VisualAddress> targets, facing;
    std::vector<VisualCue> Playing() const override
    {
        return playing;
    }
    VisualAnchor Anchor(uint32_t aHandle) const override
    {
        if (const auto it = anchors.find(aHandle); it != anchors.end())
            return it->second;
        for (const auto& [id, object] : objects)
            if (object.address.handle == aHandle)
                return {id};
        return {};
    }
    // 19730: an enchanted reference glows again each time its 3D is set. 41398 ends every temp effect.
    std::map<uint32_t, uint32_t> enchanted;
    unsigned clears{};
    void Loaded3D()
    {
        for (const auto& [form, shader] : enchanted)
            if (!Glowing(form))
                playing.push_back({.target = form, .form = shader, .lifetime = -1.f});
    }
    [[nodiscard]] bool Glowing(uint32_t aForm) const
    {
        return std::ranges::any_of(playing, [&](const VisualCue& aCue) {
            return aCue.target == aForm && enchanted.contains(aForm) && aCue.form == enchanted.at(aForm);
        });
    }
    void ClearEffects() override
    {
        ++clears;
        playing.clear();
    }
    bool Draw(const WorldVisual& aVisual, VisualAddress aTarget, VisualAddress aFacing) override
    {
        if (aTarget.form && (!objects.contains(aTarget.form) || (!aVisual.stop && !At(aTarget.form).model)))
            return false;
        targets.push_back(aTarget);
        facing.push_back(aFacing);
        draws.push_back(aVisual);
        return true;
    }
    std::map<SubjectId, DropSite> sites;
    std::set<uint32_t> items, npcs, hazards;
    std::vector<ActorLife> moves;
    std::function<void(uint32_t, const ObjectPose&)> onMove;
    std::map<SubjectId, ObjectPose> actorPlaces;
    bool MoveNpc(const ActorSource& aActor, const MoveMarker& aMarker, const NpcMove& aMove) override
    {
        ObjectPose pose;
        if (const auto* ref = std::get_if<ObjectAddress>(&aMarker))
        {
            REQUIRE(At(ref->form).address == *ref);
            pose = At(ref->form).state.pose;
        }
        else
        {
            const auto* source = std::get_if<ActorSource>(&aMarker);
            const auto body = source ? source->body : std::get<ActorLife>(aMarker);
            REQUIRE(body == aMove.target);
            if (!actorPlaces.contains(body.actor))
                return false;
            pose = actorPlaces.at(body.actor);
        }
        for (size_t i = 0; i < pose.position.size(); ++i)
            pose.position[i] += aMove.offset[i];
        moves.push_back(aActor.body);
        if (onMove)
            onMove(aActor.handle, pose);
        return true;
    }
    std::set<uint32_t> solid; // activators and other bases that are neither loose items nor NPCs
    std::vector<uint32_t> spawned;
    std::function<void(uint32_t, const DropSite&)> onSpawn;
    std::optional<SpawnPoint> SpawnLocation(ActorLife aBody, bool, uint32_t aBase) override
    {
        if (!sites.contains(aBody.actor) || (!items.contains(aBase) && !npcs.contains(aBase) && !solid.contains(aBase)))
            return {};
        return SpawnPoint{sites.at(aBody.actor), items.contains(aBase)};
    }
    std::vector<ScriptBlast> blasts;
    void PlaceBlast(const ScriptBlast& aBlast) override
    {
        blasts.push_back(aBlast);
    }
    std::vector<WorldCommand> refused;
    void Refused(const WorldCommand& aCommand) override
    {
        refused.push_back(aCommand);
    }
    void Spawn(uint32_t aBase, const DropSite& aSite) override
    {
        spawned.push_back(aBase);
        if (onSpawn)
            onSpawn(aBase, aSite);
    }
    std::map<uint32_t, GlobalReading> globals;
    mutable int scans{}, reads{};
    int globalEdits{};
    std::vector<GlobalReading> Variables() const override
    {
        ++scans;
        std::vector<GlobalReading> all;
        all.reserve(globals.size());
        for (const auto& [_, row] : globals)
            all.push_back(row);
        return all;
    }
    std::optional<GlobalReading> Variable(uint32_t aForm) const override
    {
        ++reads;
        if (const auto it = globals.find(aForm); it != globals.end())
            return it->second;
        return {};
    }
    void SetVariable(uint32_t aForm, float aValue) override
    {
        ++globalEdits;
        globals.at(aForm).value = aValue;
    }
    std::map<uint32_t, ObjectFacts> objects;
    std::map<uint32_t, std::string> poses;
    std::vector<ActorLife> activations, events;
    std::vector<std::string> clips;
    std::vector<TrapTouch> contacts;
    std::vector<TrapBlow> hits;
    std::map<SubjectId, float> health;
    std::vector<uint32_t> births;
    std::vector<uint32_t> attached;
    uint32_t next{0xff00f000};
    int opens{}, snaps{}, picks{}, edits{}, damages{}, posesApplied{}, clipAttempts{};
    mutable int inspections{};
    mutable std::vector<ObjectAddress> checked;
    bool refuse{}, busy{}, deferMove{};
    int recordWrites{};
    std::optional<ObjectPose> queuedPose;
    std::map<uint32_t, float> caps;
    std::set<uint32_t> broken;
    // 14158 stops at a capped stage, even with allowDestroyed. The model changes at zero.
    void Cut(uint32_t aForm, float aTarget)
    {
        auto& state = At(aForm).state;
        if (const auto it = caps.find(aForm); it != caps.end() && state.health > it->second && aTarget < it->second)
            aTarget = it->second;
        state.health = aTarget;
        if (aTarget == 0)
        {
            state.flags.destroyed = true;
            broken.insert(aForm);
        }
    }

    ObjectFacts& Put(uint32_t aForm, ObjectKind aKind)
    {
        auto& row = objects[aForm];
        row = {{aForm, aForm + 12}, 0x1402, aKind};
        if (aKind == ObjectKind::Cell)
            row.base = 0;
        row.model = true;
        row.state.pose.cell = 0x12;
        return row;
    }
    ObjectFacts& At(uint32_t aForm)
    {
        return objects.at(aForm);
    }
    Activation ReadPress(uint32_t aForm)
    {
        const auto& here = At(aForm);
        return {aForm, here.base, here.kind, here.state.lock.locked, here.state.open, here.blocked, here.moving,
                here.state.lock.level};
    }
    PressStep Press(Game& aGame, uint32_t aForm)
    {
        auto& here = At(aForm);
        const auto step = aGame.Objects().Inputs()->Press(ReadPress(aForm));
        if (step == PressStep::Predict)
            static_cast<void>(Pull(here));
        return step;
    }
    std::vector<uint32_t> Attached(ObjectScan) const override
    {
        return attached;
    }
    bool NeedsInspection(uint32_t aForm, ObjectScan aScan) const override
    {
        const auto found = objects.find(aForm);
        if (found == objects.end())
            return false;
        if (aScan != ObjectScan::Poses && AccessFields(found->second.kind))
            return true;
        const auto fields = found->second.recorded;
        return aScan == ObjectScan::ChangesAndAccess ? fields != 0 : (fields & (ObjectGraph | ObjectOpen)) != 0;
    }
    bool Alive(ObjectAddress aObject) const override
    {
        checked.push_back(aObject);
        const auto it = objects.find(aObject.form);
        return it != objects.end() && it->second.address == aObject && !it->second.state.flags.deleted;
    }
    std::optional<ObjectFacts> Inspect(uint32_t aForm) const override
    {
        ++inspections;
        if (objects.contains(aForm))
            return objects.at(aForm);
        return {};
    }
    std::string Pose(ObjectAddress aObject) const override
    {
        return poses.contains(aObject.form) ? poses.at(aObject.form) : "";
    }
    std::optional<ObjectAddress> Create(const ObjectReport& aObject) override
    {
        const auto kind = hazards.contains(aObject.base) ? ObjectKind::Hazard : ObjectKind::Activator;
        auto& here = Put(next++, kind);
        here.base = aObject.base;
        here.state.pose = aObject.state.pose;
        births.push_back(here.address.form);
        return here.address;
    }
    void Record(ObjectAddress aObject, uint32_t aFields, uint32_t aRecorded) override
    {
        auto& here = At(aObject.form);
        REQUIRE(here.address == aObject);
        ++recordWrites;
        here.recorded = (here.recorded & ~aFields) | (aRecorded & aFields);
    }
    void Apply(ObjectAddress aObject, const ObjectReport& aReport, NativeEdit aEdit) override
    {
        auto& here = At(aObject.form);
        REQUIRE(here.address == aObject);
        ++edits;
        auto& state = here.state;
        const auto& from = aReport.state;
        if (aEdit.fields & ObjectFlags)
        {
            state.flags = from.flags;
            if (from.flags.disabled)
                here.model = false;
        }
        if (aEdit.fields & ObjectLocked)
        {
            state.lock = from.lock;
            here.recorded |= ObjectLocked; // 19512
        }
        if (aEdit.fields & ObjectOpen)
        {
            state.open = from.open;
            ++opens;
            if (aEdit.snap && here.model)
                ++snaps;
        }
        if (aEdit.fields & ObjectHarvest)
            state.harvested = from.harvested;
        if (aEdit.fields & ObjectScale)
            state.scale = from.scale;
        if (aEdit.fields & ObjectOwner)
            state.owner = from.owner;
        if (aEdit.fields & ObjectMove)
        {
            if (deferMove)
                queuedPose = from.pose;
            else
                state.pose = from.pose;
        }
        if (aEdit.fields & ObjectHealth)
        {
            REQUIRE(here.model);
            ++damages;
            if (from.health > state.health)
            {
                broken.erase(aObject.form);
                state.health = from.health;
            }
            else
            {
                float before{};
                do
                {
                    before = state.health;
                    Cut(aObject.form, from.health);
                } while (NextDamage(before, state.health, from.health));
            }
        }
        if (aEdit.fields & ObjectGraph)
        {
            REQUIRE(here.model);
            poses[aObject.form] = aReport.graph;
            ++posesApplied;
        }
        if (aEdit.fields & CellAccess)
            state.access = from.access;
    }
    PullResult Pull(ObjectFacts& aObject)
    {
        if (refuse || aObject.blocked)
            return {};
        if (aObject.kind == ObjectKind::Door)
        {
            ++opens;
            aObject.state.open = !aObject.state.open;
        }
        if (aObject.kind == ObjectKind::Lever)
        {
            clips.emplace_back("Lever_PlayerPush");
            return {true, clips.back()};
        }
        if (aObject.kind == ObjectKind::Plant)
        {
            ++picks;
            aObject.state.harvested = true;
        }
        return {true};
    }
    PullResult Activate(ObjectAddress aObject, ActorLife aPlayer, bool) override
    {
        activations.push_back(aPlayer);
        return Pull(At(aObject.form));
    }
    void HarvestEvent(ObjectAddress, ActorLife aPlayer) override
    {
        events.push_back(aPlayer);
    }
    bool offCamera{};
    std::set<uint32_t> moving, frozen;
    void KeepMoving(ObjectAddress aObject) override
    {
        moving.insert(aObject.form);
        frozen.erase(aObject.form);
    }
    bool Play(ObjectAddress aObject, const std::string& aEvent) override
    {
        ++clipAttempts;
        if (busy || frozen.contains(aObject.form))
            return false;
        clips.push_back(aEvent);
        // UpdateAnimationJob 19204 skips an object out of sight: its clip never ends, and it refuses the next.
        if (offCamera && !moving.contains(aObject.form))
            frozen.insert(aObject.form);
        return true;
    }
    bool Touch(ObjectAddress, const TrapTouch& aTouch) override
    {
        contacts.push_back(aTouch);
        return true;
    }
    void Hit(ObjectAddress, const TrapBlow& aHit) override
    {
        hits.push_back(aHit);
        if (health.contains(aHit.target.actor))
            health.at(aHit.target.actor) -= aHit.damage;
    }
};
} // namespace Coop::Tests

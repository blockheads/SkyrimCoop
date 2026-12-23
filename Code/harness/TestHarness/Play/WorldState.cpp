#include <Diagnostics/EngineReads.h>
#include <Animation/GraphReference.h>
#include <BSAnimationGraphManager.h>
#include <Components/TESContainer.h>
#include <ExtraData/ExtraCharge.h>
#include <ExtraData/ExtraOwnership.h>
#include <Forms/TESBoundObject.h>
#include <Forms/TESObjectCELL.h>
#include <Havok/hkbBehaviorGraph.h>
#include <Misc/GameVM.h>
#include <NetImmerse/NiNode.h>
#include <RTTI.h>
#include <SaveLoad.h>
#include <TES.h>
#include <TESObjectREFR.h>
#include <TestHarness/Play/BodyFixture.h>
#include <TestHarness/Play/BodyReads.h>
#include <TestHarness/Play/LocalPlay.h>
#include <TestHarness/Play/WorldReads.h>
#include <Utils.h>
#include <adapters/Inventory/Aliases.h>
#include <adapters/Inventory/PlacedItems.h>
#include <cstdlib>
#include <format>
#include <inventory/StackTypes.h>
#include <string>
#include <utility>
#include <vector>

namespace TestHarness::Scenery
{
std::array<float, 3> Point(const NiPoint3& aPoint)
{
    return {aPoint.x, aPoint.y, aPoint.z};
}

uint32_t Changes(const TESObjectREFR& aRef)
{
    const auto* game = BGSSaveLoadGame::Get();
    if (!game || !game->saveLoadChanges || !game->HasChange(aRef, UINT32_MAX))
        return 0;
    return game->ChangeFlags(aRef, UINT32_MAX);
}

namespace
{
std::array<float, 9> Rotation(const NiAVObject::Transform& aTransform)
{
    std::array<float, 9> result{};
    size_t index{};
    for (const auto& row : aTransform.rotate)
        for (const float value : row)
            result[index++] = value;
    return result;
}

Json Pose(const NiAVObject& aRoot)
{
    // Comparisons use breadth-first names (Door, Door#2, ...). A billboard follows the local camera.
    auto pose = Json::object();
    std::vector<const NiAVObject*> queue{&aRoot};
    for (size_t i = 0; i < queue.size() && pose.size() < 64; ++i)
    {
        const auto* object = queue[i];
        if (Cast<NiBillboardNode>(object))
            continue;
        if (object->name && *object->name)
        {
            std::string key = object->name;
            for (int n = 2; pose.contains(key); ++n)
                key = std::format("{}#{}", object->name, n);
            pose[key] = {{"position", Point(object->world.translate)}, {"rotate", Rotation(object->world)},
                         {"local_position", Point(object->local.translate)}, {"local_rotate", Rotation(object->local)}};
        }
        if (const auto* node = Cast<NiNode>(object))
            for (uint16_t j = 0; node->children.data && j < node->children.length; ++j)
                if (const auto* child = node->children.data[j])
                    queue.push_back(child);
    }
    return pose;
}

void Graph(TESObjectREFR& aRef, Json& aRow)
{
    std::map<std::string, uint32_t> variables;
    WithGraphReference<BSAnimationGraphManager>(
        [&](auto** out) { return EngineVirtual(aRef.animationGraphHolder).GetBSAnimationGraph(out); },
        [&](auto* manager) {
            const BSScopedLock<BSRecursiveLock> lock(manager->lock);
            const auto* graph = manager->GetGraph();
            const auto* values = graph && graph->behaviorGraph ? graph->behaviorGraph->animationVariables : nullptr;
            if (!values || !values->data)
                return false;
            for (const auto& [index, name] : manager->DumpAnimationVariables(false))
                if (index < values->size)
                    variables[name] = values->data[index];
            return true;
        });
    if (!variables.empty())
        aRow["graph"] = variables;
}

void Model(TESObjectREFR& aRef, const NiNode& aNode, bool aDetails, Json& aRow)
{
    const auto* parent = aNode.parent;
    aRow["hidden"] = (aNode.flags & NiAVObject::kHidden) != 0;
    aRow["flags_3d"] = aNode.flags;
    aRow["position_3d"] = Point(aNode.world.translate);
    aRow["branch"] = {{"name", parent && parent->name ? parent->name : ""},
                      {"index", parent && parent->parent ? static_cast<int32_t>(parent->parentIndex) : -1}};
    if (!aDetails)
        return;
    if (auto pose = Pose(aNode); !pose.empty())
        aRow["pose"] = std::move(pose);
    if (auto bodies = BodyCollisions(aRef); !bodies.empty())
    {
        aRow["collision"] = std::move(bodies);
        // Moved this session: our physics wrote to it or holds its track (an unmoved one is compared loosely).
        const auto subject = aRef.IsTemporary() ? Coop::Native::PlacedId(&aRef) : std::optional{Coop::SubjectId{aRef.formID}};
        aRow["moved"] = Bodies::Written(aRef.formID) || (subject && Coop::LocalPlay::ReadBody({*subject}).has_value());
    }
}

// 16039 only finds existing changes. Inspecting a chest must never roll its leveled lists.
void Contents(const TESObjectREFR& aRef, const TESContainer& aBase, Json& aRow)
{
    std::map<TESForm*, Coop::StackCounts> counts;
    for (uint32_t i = 0; aBase.entries && i < aBase.count; ++i)
    {
        const auto* entry = aBase.entries[i];
        if (entry && entry->form && entry->form->formType != FormType::LeveledItem)
            counts.try_emplace(entry->form);
    }
    if (const auto* changes = aRef.FindContainerChanges(); changes && changes->entries)
        for (const auto* entry : *changes->entries)
        {
            if (!entry || !entry->form)
                continue;
            auto& count = counts[entry->form];
            count.delta = entry->count;
            if (entry->dataList)
                for (const auto* list : *entry->dataList)
                    if (list && list->Contains(ExtraDataType::LeveledItem))
                        count.rolled = true;
        }
    auto items = Json::object();
    for (auto& [item, count] : counts)
    {
        if (!Cast<TESBoundObject>(item) || item->formType == FormType::LeveledItem)
            continue;
        // 14529 returns a signed int, including negative base counts.
        count.base = static_cast<uint64_t>(std::abs(int64_t{static_cast<int32_t>(aBase.GetItemCount(item))}));
        if (const auto total = count.Total())
            items[std::format("{:X}", item->formID)] = total;
    }
    aRow["items"] = std::move(items);
    if (const auto leveled = aRef.CountLeveledEntries())
        aRow["leveled"] = leveled;
}

struct Snapshot
{
    bool details{};
    Visuals visuals;
    std::vector<std::string> scripts;
    BSScript::IVirtualMachine* vm{};
    BSScript::IObjectHandlePolicy* policy{};

    void Scripts(const TESObjectREFR& aRef, Json& aRow) const
    {
        if (!policy)
            return;
        const auto handle = policy->GetHandleForObject(static_cast<uint32_t>(aRef.formType), &aRef);
        if (!handle || handle == policy->EmptyHandle())
            return;
        for (const auto& name : scripts)
        {
            BSScript::Object* script{};
            const bool bound = vm->FindBoundObject(handle, name.c_str(), &script);
            if (script)
            {
                script->DecRef();
                if (bound)
                    aRow["scripts"].push_back(name);
            }
        }
    }

    Json Read(TESObjectREFR& aRef, uint32_t aCell) const
    {
        const auto type = aRef.baseForm->formType;
        const auto* node = aRef.GetNiNode();
        Json row{{"id", aRef.formID}, {"base", aRef.baseForm->formID}, {"type", static_cast<uint8_t>(type)},
                 {"cell", aCell}, {"flags", aRef.formFlags}, {"position", Point(aRef.position)},
                 {"rotation", Point(aRef.rotation)}, {"scale", static_cast<float>(aRef.scale) / 100.f},
                 {"has_3d", node != nullptr}};
        if (const auto taker = Coop::LocalPlay::TakenBy(Coop::SubjectId{aRef.formID}))
            row["taken_by"] = static_cast<uint64_t>(*taker);
        if (node)
            Model(aRef, *node, details, row);
        if (const auto* lock = aRef.GetLock())
            row["lock"] = {{"locked", lock->IsLocked()}, {"level", lock->lockLevel}};
        if (type == FormType::Door || type == FormType::Container)
            if (const auto open = aRef.GetOpenState())
                row["open_state"] = static_cast<uint8_t>(open);
        const auto* owner = static_cast<const ExtraOwnership*>(aRef.extraData.GetByType(ExtraDataType::Ownership));
        if (owner && owner->owner)
            row["owner"] = owner->owner->formID;
        if (const auto flags = Changes(aRef))
            row["changes"] = flags;
        if (aRef.formType == FormType::Character)
            row["actor"] = true;
        else
        {
            if (const auto* base = aRef.GetContainer())
                Contents(aRef, *base, row);
            if (aRef.HasStoredChanges())
                row["stored"] = true;
            // The quest (above) and alias (below) a lying item is bound to.
            if (aRef.IsTemporary())
                if (const auto alias = Coop::Native::ReadAlias(aRef.extraData); alias && *alias != Coop::SubjectId{})
                    row["alias"] = static_cast<uint64_t>(*alias);
        }
        if (aRef.extraData.GetByType(ExtraDataType::RefrPath))
            row["on_path"] = true;
        // An enchanted item's charge: none reads as -1, which lets its enchant shader play (11706, 19730).
        if (const auto* charge = static_cast<const ExtraCharge*>(aRef.extraData.GetByType(ExtraDataType::Charge)))
            row["charge"] = charge->fCharge;
        Scripts(aRef, row);
        if (details)
        {
            Graph(aRef, row);
            if (const auto it = visuals.find(aRef.formID); it != visuals.end())
                row["effects"] = it->second;
        }
        return row;
    }
};
} // namespace

Json WorldState(const Json& aRequest)
{
    const auto* world = TES::Get();
    const auto* game = BGSSaveLoadGame::Get();
    if (!world || !game || !game->saveLoadChanges || game->IsSavingOrLoading())
        return Error("world change records unavailable");
    std::set<uint32_t> ids;
    if (const auto it = aRequest.find("ids"); it != aRequest.end())
    {
        if (!it->is_array())
            return Error("expected an array of reference ids");
        for (const auto& value : *it)
        {
            const auto id = Number(value);
            if (!id || !*id)
                return Error("invalid reference id");
            ids.insert(*id);
        }
    }
    Snapshot snapshot;
    if (aRequest.contains("scripts") && !aRequest.at("scripts").is_array())
        return Error("expected an array of script names");
    snapshot.scripts = aRequest.value("scripts", std::vector<std::string>{});
    if (!snapshot.scripts.empty())
    {
        const auto* engine = GameVM::Get();
        snapshot.vm = engine ? engine->virtualMachine : nullptr;
        snapshot.policy = snapshot.vm ? snapshot.vm->GetObjectHandlePolicy() : nullptr;
        if (!snapshot.policy)
            return Error("cannot inspect bound scripts");
    }
    snapshot.details = aRequest.value("details", false);
    if (snapshot.details)
    {
        auto* lists = ProcessLists::Get();
        if (!lists)
            return Error("reference effects unavailable");
        for (const auto& row : Diagnostics::Visuals(true))
            if (const auto target = TESObjectREFR::FormIdByHandle(row.target); target && row.form)
                snapshot.visuals[target].insert(row.form);
    }
    const auto cells = world->AttachedCells();
    if (cells.empty())
        return Error("no attached cells");
    Json reply{{"ok", true}, {"references", Json::array()}};
    auto& rows = reply["references"];
    std::set<uint32_t> listed;
    for (auto* cell : cells)
        for (auto* ref : cell->GetReferences())
            if (ref->baseForm && (ids.empty() || ids.contains(ref->formID)))
            {
                rows.push_back(snapshot.Read(*ref, cell->formID));
                listed.insert(ref->formID);
            }
    // anywhere: a reference asked for by id that no attached cell lists, read from its own parent cell.
    if (aRequest.value("anywhere", false))
        for (const auto id : ids)
        {
            auto* ref = listed.contains(id) ? nullptr : Cast<TESObjectREFR>(TESForm::GetById(id));
            if (!ref || !ref->baseForm)
                continue;
            auto* parent = ref->GetParentCellEx();
            auto row = snapshot.Read(*ref, parent ? parent->formID : 0);
            row["attached"] = false;
            if (parent)
            {
                Json where{{"interior", parent->IsInterior()}, {"state", parent->cellFlags[4]}};
                if (int32_t x{}, y{}; parent->GetGrid(x, y))
                    where["grid"] = {x, y};
                row["parent"] = std::move(where);
            }
            rows.push_back(std::move(row));
        }
    return reply;
}
} // namespace TestHarness::Scenery

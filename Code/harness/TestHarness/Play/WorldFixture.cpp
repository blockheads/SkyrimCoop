#include <Actor.h>
#include <ExtraData/ExtraLock.h>
#include <ExtraData/ExtraObjectHealth.h>
#include <ExtraData/ExtraTeleport.h>
#include <Forms/TESGlobal.h>
#include <Forms/TESNPC.h>
#include <Forms/TESObjectCELL.h>
#include <Functions/Forms.h>
#include <Functions/References.h>
#include <Memory.h>
#include <Misc/BSString.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <TestHarness/Play/WorldReads.h>
#include <adapters/World/WorldRefs.h>
#include <cstddef>
#include <memory>

namespace TestHarness
{
namespace
{
using Scenery::Error;
using Scenery::Json;
using Scenery::Number;

Json Objects()
{
    const auto* player = PlayerCharacter::Get();
    auto* cell = player ? player->GetParentCellEx() : nullptr;
    if (!cell)
        return Error("no player cell");
    Json reply{{"ok", true}, {"objects", Json::array()}};
    for (auto* ref : cell->GetReferences())
    {
        if (!ref->baseForm || ref->IsDeleted())
            continue;
        const auto type = ref->baseForm->formType;
        const bool door = type == FormType::Door;
        if (!door && type != FormType::Container && type != FormType::Furniture && type != FormType::Activator)
            continue;
        const auto* name = ref->GetName();
        const auto* lock = ref->GetLock();
        reply["objects"].push_back({{"id", ref->formID},
                                    {"base", ref->baseForm->formID},
                                    {"activator", type == FormType::Activator},
                                    {"lever", ref->IsActivatorFurniture()},
                                    {"door", door},
                                    {"furniture", type == FormType::Furniture},
                                    {"container", type == FormType::Container},
                                    {"name", name ? name : ""},
                                    {"load_door", door && ref->extraData.Contains(ExtraDataType::Teleport)},
                                    {"position", Scenery::Point(ref->position)},
                                    {"open_state", door ? static_cast<uint8_t>(ref->GetOpenState()) : 0},
                                    {"has_lock", lock != nullptr},
                                    {"locked", lock && lock->IsLocked()},
                                    {"lock_level", lock ? lock->lockLevel : 0}});
    }
    return reply;
}

Json ActivateText(TESObjectREFR& aRef)
{
    auto* base = aRef.formType == Actor::Type ? Cast<TESNPC>(aRef.baseForm) : nullptr;
    if (!base)
        return Error("not an actor with an NPC base here");

    // As in MountStatus, query the installed prompt hook and release the engine string's allocation.
    ENGINE_FUNCTION(prompt, 24716);
    alignas(BSString) std::byte storage[sizeof(BSString)];
    auto* text = std::construct_at(reinterpret_cast<BSString*>(storage));
    const bool offered = prompt(base, &aRef, text);
    const std::unique_ptr<char, decltype(&Memory::Free)> data(const_cast<char*>(text->AsAscii()), &Memory::Free);
    return {{"ok", true}, {"text", offered && data ? data.get() : ""}};
}

Json Destruction(TESObjectREFR& aRef)
{
    const auto* health = static_cast<const ExtraObjectHealth*>(aRef.extraData.GetByType(ExtraDataType::ObjectHealth));
    return {{"ok", true},
            {"health", health ? health->health : -1.f},
            {"destroyed", (aRef.formFlags & 0x800000) != 0}, // SetDestroyed (14649)
            {"stage_model", aRef.extraData.Contains(ExtraDataType::ModelSwap)},
            {"has_3d", aRef.GetNiNode() != nullptr}};
}

// GetLock (20223) can follow a teleport link. For this diagnostic show which end actually owns the data.
const Lock* OwnLock(const TESObjectREFR& aRef)
{
    const auto* extra = static_cast<const ExtraLock*>(aRef.extraData.GetByType(ExtraDataType::Lock));
    return extra ? extra->lock : nullptr;
}

Json DoorLock(const TESObjectREFR& aRef)
{
    const auto* teleport = static_cast<const ExtraTeleport*>(aRef.extraData.GetByType(ExtraDataType::Teleport));
    const auto* data = teleport ? teleport->teleportData : nullptr;
    const Coop::Native::HeldObject held({0, data ? data->linkedDoor : 0});
    const auto* linked = held.Get();
    const auto* own = OwnLock(aRef);
    const auto* other = linked ? OwnLock(*linked) : nullptr;
    return {{"ok", true},
            {"own_lock", own != nullptr},
            {"locked", own && own->IsLocked()},
            {"level", own ? own->lockLevel : 0},
            {"changes", Scenery::Changes(aRef)},
            {"linked", linked ? linked->formID : 0},
            {"linked_exists", linked != nullptr},
            {"linked_own_lock", other != nullptr},
            {"linked_locked", other && other->IsLocked()},
            {"linked_level", other ? other->lockLevel : 0},
            {"linked_changes", linked ? Scenery::Changes(*linked) : 0}};
}

Json ChangeLock(TESObjectREFR& aRef, const Json& aRequest)
{
    const auto level = aRequest.contains("level") ? Number(aRequest.at("level")) : std::optional<uint32_t>{0};
    if (!level || *level > UINT8_MAX)
        return Error("lock level must be an integer from 0 to 255");
    const bool locked = aRequest.value("locked", true);
    auto* lock = aRef.GetLock();
    if (!lock)
    {
        if (!locked && !*level)
            return {{"ok", true}}; // Already unlocked with no level.
        lock = aRef.CreateLock();
        if (!lock)
            return Error("could not create a lock");
    }

    lock->lockLevel = static_cast<uint8_t>(*level);
    lock->SetLock(locked);
    ENGINE_FUNCTION(changed, 19512);
    changed(&aRef);
    const auto* actual = aRef.GetLock();
    if ((actual && actual->IsLocked()) != locked || (actual ? actual->lockLevel : 0u) != *level)
        return Error("lock change did not take effect");
    return {{"ok", true}};
}

Json Open(TESObjectREFR& aRef, const Json& aRequest)
{
    const bool open = aRequest.value("open", false);
    const bool snap = aRequest.value("snap", true);
    if (!aRef.SetOpenState(open, snap))
    {
        const auto state = aRef.GetOpenState();
        const bool moving = state == (open ? TESObjectREFR::kOpening : TESObjectREFR::kClosing);
        if (state != (open ? TESObjectREFR::kOpen : TESObjectREFR::kClosed) && (snap || !moving))
            return Error("could not set open state");
    }
    return {{"ok", true}};
}
} // namespace

std::optional<Json> WorldFixture(std::string_view aCommand, const Json& aRequest)
{
    try
    {
        if (aCommand == "world_state")
            return Scenery::WorldState(aRequest);
        if (aCommand == "objects")
            return Objects();
        if (aCommand == "form_save" || aCommand == "form_load")
            return Scenery::FormBuffer(aRequest, aCommand == "form_load");
        if (aCommand == "global")
        {
            const auto id = Number(aRequest.at("global"));
            const auto* global = id && *id ? Cast<TESGlobal>(TESForm::GetById(*id)) : nullptr;
            if (!global || global->IsDeleted())
                return Error("no such global");
            return Json{{"ok", true}, {"value", global->f}};
        }

        const bool prompt = aCommand == "activate_text";
        const bool effects = aCommand == "reference_effects";
        if (!prompt && !effects && aCommand != "ref_enabled" && aCommand != "destruction" && aCommand != "lock" &&
            aCommand != "door_lock" && aCommand != "door_open")
            return {};

        const auto id = Number(aRequest.at(prompt ? "ref" : effects ? "form" : "object"));
        auto* ref = id && *id ? Cast<TESObjectREFR>(TESForm::GetById(*id)) : nullptr;
        if (!ref || ref->IsDeleted())
            return Error("no such reference");
        if (prompt)
            return ActivateText(*ref);
        if (effects)
            return Scenery::ReferenceEffects(*ref);
        if (aCommand == "ref_enabled")
            return Json{{"ok", true}, {"enabled", !ref->IsDisabled()}};
        if (aCommand == "destruction")
            return Destruction(*ref);
        if (!ref->baseForm || (ref->baseForm->formType != FormType::Door && ref->baseForm->formType != FormType::Container))
            return Error("no such door or container");
        if (aCommand == "door_lock")
            return DoorLock(*ref);
        if (ref->IsStillLoading())
            return Error("door or container is still loading");
        return aCommand == "lock" ? ChangeLock(*ref, aRequest) : Open(*ref, aRequest);
    }
    catch (const Json::exception&)
    {
        return Error("missing or invalid world command argument");
    }
}
} // namespace TestHarness

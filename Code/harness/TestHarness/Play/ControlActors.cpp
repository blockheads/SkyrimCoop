#include <AI/AIProcess.h>
#include <DefaultObjectManager.h>
#include <EquipManager.h>
#include <Events/EventDispatcher.h>
#include <ExtraData/ExtraDataList.h>
#include <ExtraData/ExtraPackageData.h>
#include <Forms/SpellItem.h>
#include <Forms/TESNPC.h>
#include <Forms/TESPackage.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/Forms.h>
#include <Functions/References.h>
#include <Memory.h>
#include <Misc/BSString.h>
#include <Play/Runtime.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <TestHarness/Play/ControlStage.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Mounts/Riding.h>
#include <copy/rules/Population.h>
#include <cstddef>
#include <game/Game.h>
#include <glm/glm.hpp>
#include <memory>

namespace TestHarness::Controls
{
namespace
{
const Coop::Native::ActorCopies& Copies()
{
    return *static_cast<const Coop::Native::ActorCopies*>(Coop::Runtime::Ports().copies);
}

Json LowerHands(Actor& aActor)
{
    auto* manager = EquipManager::Get();
    if (!manager || !aActor.currentProcess || Copies().Mode(&aActor) != Coop::ActorMode::Local)
        return Failure("no such owner with a process");

    ENGINE_FUNCTION(spell, 38903);
    ENGINE_FUNCTION(item, 38901);
    const auto& slots = DefaultObjectManager::Get();
    for (uint32_t hand = 0; hand < 2; ++hand)
    {
        if (!aActor.currentProcess)
            return Failure("lost the actor's process");
        auto* held = aActor.currentProcess->equippedObject[hand];
        if (!held)
            continue;
        if (Cast<SpellItem>(held))
            spell(manager, &aActor, held, hand);
        else
            item(manager, &aActor, held, nullptr, 1, hand ? slots.rightEquipSlot : slots.leftEquipSlot, false, false,
                 true, false, nullptr);
    }
    return {{"ok", true}};
}

Json MoveActor(Actor& aActor, const Json& aRequest)
{
    auto* player = PlayerCharacter::Get();
    if (!player || &aActor == player)
        return Failure("move_actor needs an NPC");

    const bool home = aRequest.value("home", false);
    auto* cell = player->GetParentCellEx();
    const auto at = PointIn(aRequest.value("position", Json()));
    if (!home && (!cell || !at))
        return Failure("need the player's cell and a position");

    // Leave furniture before moving. MoveToMyEditorLocation is also the Papyrus home path.
    ENGINE_FUNCTION(stopUsing, 38697);
    if (aActor.currentProcess)
        stopUsing(&aActor, true);
    if (home)
    {
        ENGINE_FUNCTION(moveHome, 19516);
        if (!moveHome(&aActor, nullptr, false))
            return Failure("no editor location");
    }
    else
        aActor.MoveTo(cell, NiPoint3(glm::vec3((*at)[0], (*at)[1], (*at)[2])));
    return {{"ok", true}};
}

Json PutPackage(Actor& aActor, uint32_t aPackage)
{
    auto* package = Cast<TESPackage>(TESForm::GetById(aPackage));
    auto* events = EventDispatcherManager::Get();
    if (!package || !events || !aActor.currentProcess || Copies().Mode(&aActor) != Coop::ActorMode::Local)
        return Failure("no such owner, AI process or package");
    aActor.PutOwnerPackage(package);
    if (!aActor.currentProcess || aActor.currentProcess->currentPackage.package != package)
        return Failure("package did not start");

    // Notify the normal TESPackageEvent sinks, as the start sender (39434) does.
    const TESPackageEvent event{&aActor, aPackage, TESPackageEvent::kStart};
    ENGINE_FUNCTION(send, 39769);
    send(&events->packageEvent, &event);
    return {{"ok", true}};
}

Json IdleCopy(Actor& aActor)
{
    const auto& copies = Copies();
    const auto seen = copies.ReadSimulation(&aActor);
    const auto step = Coop::DecideActorStep(Coop::ActorJob::ChoosePackage, seen.mode,
                                            Coop::Native::Riding::Driving(&aActor), seen.following);
    if (!aActor.currentProcess || !seen.copy || step != Coop::ActorStep::KeepIdle)
        return Failure("no idle-capable copy with a process");
    // The adapter remembers the installed package for the copy's eventual release.
    copies.KeepIdlePackage(aActor, *seen.copy);
    const auto* running = aActor.currentProcess ? aActor.currentProcess->currentPackage.package : nullptr;
    if (!running || running->packType != TESPackage::kDoNothing)
        return Failure("copy did not take the idle package");
    return {{"ok", true}};
}

// One of the NPC's own packages that Skyrim gives data, started as its owner's game starts it (38959). A copy runs
// none after it is taken over. This is the package it still ran when it loaded from the host's image.
TESPackage* RunOwnPackage(Actor& aActor)
{
    constexpr uint32_t neverStored = 0x800; // 39186 returns at once for it
    auto* base = Cast<TESNPC>(aActor.baseForm);
    auto* process = aActor.currentProcess;
    if (!base || !process)
        return nullptr;
    for (auto* package : base->aiForm.AIPackList)
    {
        if (!package || package->IsDeleted() || (package->packFlags & neverStored))
            continue;
        aActor.PutOwnerPackage(package);
        if (process->currentPackage.package == package && process->currentPackage.data)
            return package;
    }
    return nullptr;
}

Json StorePackage(Actor& aActor, bool aOwn)
{
    auto* process = aActor.currentProcess;
    if (!process)
        return Failure("no AI process");
    const char* source = "running";
    if (aOwn && (!process->currentPackage.package || !process->currentPackage.data))
    {
        if (!RunOwnPackage(aActor))
            return Failure("none of its own packages took data");
        source = "own list";
    }
    const auto* package = process->currentPackage.package;
    if (!package)
        return Failure("no running package");
    const auto id = package->formID;
    // As an interrupting package does: dialogue, an alarm, a flee.
    ENGINE_FUNCTION(store, 39186);
    store(process, &aActor);
    const auto* data = static_cast<const ExtraPackageData*>(aActor.extraData.GetByType(ExtraDataType::PackageData));
    if (!data || !data->data || !aActor.extraData.Contains(ExtraDataType::Package))
        return Failure("no package with data stored");
    return {{"ok", true}, {"package", id}, {"source", source}};
}

Json ActivateText(Actor& aActor)
{
    auto* base = Cast<TESNPC>(aActor.baseForm);
    if (!base)
        return Failure("not an actor with an NPC base here");

    // Read the installed 24716 prompt, including the mount hook. BSString has an engine-only destructor.
    alignas(BSString) std::byte storage[sizeof(BSString)];
    auto* text = std::construct_at(reinterpret_cast<BSString*>(storage));
    ENGINE_FUNCTION(prompt, 24716);
    const bool offered = prompt(base, &aActor, text);
    const auto* data = text->AsAscii();
    std::string out = offered && data ? data : "";
    if (data)
        Memory::Free(const_cast<char*>(data));
    return {{"ok", true}, {"text", std::move(out)}};
}
} // namespace

std::optional<Json> StageActor(std::string_view aCommand, const Json& aRequest)
{
    if (aCommand != "lower_hands" && aCommand != "move_actor" && aCommand != "activate_text" &&
        aCommand != "put_package" && aCommand != "copy_do_nothing" && aCommand != "store_package_in_extra")
        return {};
    if (!Coop::Runtime::Ready())
        return Failure("not in the world yet");
    const auto id =
        aRequest.value(aCommand == "activate_text" ? "ref" : "actor", aCommand == "lower_hands" ? 0x14u : 0u);
    auto* actor = Cast<Actor>(TESForm::GetById(id));
    if (!actor || actor->IsDeleted())
        return Failure("no such actor");
    if (aCommand == "lower_hands")
        return LowerHands(*actor);
    if (aCommand == "move_actor")
        return MoveActor(*actor, aRequest);
    if (aCommand == "activate_text")
        return ActivateText(*actor);
    if (aCommand == "put_package")
        return PutPackage(*actor, aRequest.value("package", 0u));
    if (aCommand == "copy_do_nothing")
        return IdleCopy(*actor);
    return StorePackage(*actor, aRequest.value("own", false));
}
} // namespace TestHarness::Controls

#include <Crime.h>
#include <Forms/TESBoundObject.h>
#include <Forms/TESFaction.h>
#include <Forms/TESObjectCELL.h>
#include <Functions/Actor.h>
#include <Functions/Interface.h>
#include <Interface/UI.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <TES.h>
#include <TestHarness/Play/CrimeFixture.h>
#include <TestHarness/Play/CrimeReads.h>

namespace TestHarness
{
namespace
{
using Json = nlohmann::json;

Json Failure(const char* apReason)
{
    return {{"ok", false}, {"error", apReason}};
}

bool ValidFields(const Json& aRequest)
{
    if (!aRequest.is_object() || (aRequest.contains("action") && !aRequest.at("action").is_string()))
        return false;
    for (const auto* field : {"actor", "target", "witness", "type", "item", "count", "faction", "owner", "violent",
                              "nonviolent", "warnings"})
        if (const auto it = aRequest.find(field);
            it != aRequest.end() && (!it->is_number_integer() || it->get<uint64_t>() > UINT32_MAX))
            return false;
    for (const auto* field : {"enemy", "angry", "warning", "jail", "stolen"})
        if (aRequest.contains(field) && !aRequest.at(field).is_boolean())
            return false;
    return true;
}

TESForm* Form(uint32_t aId)
{
    auto* form = aId ? TESForm::GetById(aId) : nullptr;
    return form && !form->IsDeleted() && !form->IsStillLoading() ? form : nullptr;
}

Json Hold(std::string_view aAction, const Json& aRequest, PlayerCharacter& aPlayer)
{
    auto* faction = Cast<TESFaction>(Form(aRequest.value("faction", 0x28170u)));
    if (!faction || faction->IsTemporary())
        return Failure("missing crime faction");
    if (aAction == "set")
    {
        // Use the player's two native gold writes so Skyrim also emits its normal change events.
        using Set = void(PlayerCharacter*, TESFaction*, bool, uint32_t);
        const auto set =
            reinterpret_cast<Set**>(*reinterpret_cast<uintptr_t**>(&aPlayer))[SkyrimRuntime::SetCrimeGoldSlot];
        set(&aPlayer, faction, true, aRequest.value("violent", 0u));
        set(&aPlayer, faction, false, aRequest.value("nonviolent", 0u));
    }
    else if (aAction == "set_enemy")
        faction->SetPlayerEnemy(aRequest.value("enemy", false));
    else
    {
        ENGINE_FUNCTION(pay, 40659);
        pay(&aPlayer, faction, aRequest.value("jail", false), aRequest.value("stolen", false));
    }
    return CrimeReads::Bounty(aPlayer);
}

Json Lockpick(bool aUnlock, const PlayerCharacter& aPlayer)
{
    auto* ui = UI::Get();
    auto* menu = ui && !ui->closingAllMenus && ui->GetMenuOpen("Lockpicking Menu")
                     ? ui->FindMenuByName("Lockpicking Menu")
                     : nullptr;
    if (!menu)
        return Failure("no lockpicking menu");
    if (!aUnlock)
    {
        ENGINE_FUNCTION(check, 51981);
        return {{"ok", true}, {"caught", check(menu)}};
    }
    ENGINE_FUNCTION(unlock, 51968);
    unlock(menu);
    return CrimeReads::Bounty(aPlayer);
}

Json KnownCrime(const Json& aRequest, Actor& aActor, TESObjectREFR* apTarget)
{
    auto* lists = ProcessLists::Get();
    const auto type = aRequest.value("type", 0u);
    const auto id = aRequest.value("witness", 0u);
    auto* witness = Cast<Actor>(Form(id));
    if (!lists || type >= CrimeEngine::cCrimeTypes || (id && !witness))
        return Failure("invalid crime list or witness");
    const GamePtr<Actor> pin(witness);
    return {{"ok", true}, {"known", lists->HasKnownCrime(apTarget, &aActor, witness, type, 0, -1)}};
}

Json SetOwner(const Json& aRequest, const PlayerCharacter& aPlayer, TESObjectREFR* apTarget)
{
    const auto id = aRequest.value("owner", 0u);
    auto* owner = Form(id);
    if (id && (!owner || (owner->formType != FormType::Npc && owner->formType != FormType::Faction)))
        return Failure("owner must be an NPC base, faction or zero");
    if (apTarget)
        apTarget->SetOwner(owner);
    else if (auto* cell = aPlayer.GetParentCellEx())
        cell->SetOwner(owner);
    else
        return Failure("player has no cell");
    return CrimeReads::Bounty(aPlayer);
}

Json TargetAction(std::string_view aAction, const Json& aRequest, Actor& aActor, PlayerCharacter& aPlayer)
{
    const auto id = aRequest.value("target", 0u);
    auto* target = Cast<TESObjectREFR>(Form(id));
    if (id && !target)
        return Failure("missing crime target");
    const GamePtr<TESObjectREFR> pin(target);
    if (aAction == "known_crime")
        return KnownCrime(aRequest, aActor, target);
    if (!target)
        return Failure("crime action requires a target");
    if (aAction == "set_owner")
        return SetOwner(aRequest, aPlayer, target);
    if (aAction == "owns")
    {
        const auto* owner = target->GetOwner();
        return {{"ok", true}, {"owns", target->IsAnOwner(&aActor, true, false)}, {"owner", owner ? owner->formID : 0}};
    }
    if (aAction == "theft")
    {
        auto* item = Cast<TESBoundObject>(Form(aRequest.value("item", 0xFu)));
        const auto count = aRequest.value("count", 1u);
        if (!item || !count || count > INT32_MAX)
            return Failure("missing item or invalid theft count");
        ENGINE_FUNCTION(steal, 37422);
        steal(&aActor, target, item, static_cast<int32_t>(count), 0, target->GetOwner(),
              aRequest.value("warning", false));
        return CrimeReads::Bounty(aPlayer);
    }
    auto* other = Cast<Actor>(target);
    if (!other)
        return Failure("expected an actor target");
    if (aAction == "knowledge")
        return CrimeReads::Knowledge(aActor, *other);
    if (aAction == "reaction")
        return CrimeReads::Reaction(aActor, *other);
    if (aAction == "detection")
    {
        ENGINE_FUNCTION(detect, 37764);
        return {{"ok", true}, {"level", detect(&aActor, other, 3)}};
    }
    if (aAction == "pickpocket")
    {
        if (&aActor != &aPlayer || other == &aPlayer)
            return Failure("pickpocket requires the local player and another actor");
        // AttemptPickpocket (40654) reports a caught attempt with no item and count zero.
        ENGINE_FUNCTION(pick, 37423);
        pick(&aPlayer, other, nullptr, 0);
    }
    else if (aAction == "assault")
    {
        ENGINE_FUNCTION(assault, 37424);
        assault(other, &aActor, true);
    }
    else if (aAction == "murder")
    {
        ENGINE_FUNCTION(murder, 37426);
        murder(other, &aActor);
    }
    else
        return Failure("unknown crime action");
    return CrimeReads::Bounty(aPlayer);
}
} // namespace

std::optional<nlohmann::json> CrimeFixture(std::string_view aCommand, const nlohmann::json& aRequest)
{
    if (aCommand != "crime")
        return {};
    if (!ValidFields(aRequest))
        return Failure("invalid crime request");
    auto* player = PlayerCharacter::Get();
    if (!player)
        return Failure("no player");
    const auto action = aRequest.value("action", "read");
    if (action == "read")
        return CrimeReads::Bounty(*player);
    if (action == "set" || action == "set_enemy" || action == "pay")
        return Hold(action, aRequest, *player);
    if (action == "lock_check" || action == "lock_unlock")
        return Lockpick(action == "lock_unlock", *player);
    if (action == "set_cell_owner")
        return SetOwner(aRequest, *player, nullptr);
    auto& state = reinterpret_cast<CrimeEngine::Player&>(*player);
    if (action == "jail_state")
        return Json{{"ok", true},
                    {"faction", state.JailFaction ? state.JailFaction->formID : 0},
                    {"sentence", state.JailSentence}};
    if (action == "set_warnings")
    {
        state.TheftWarnings = aRequest.value("warnings", 0u);
        return CrimeReads::Bounty(*player);
    }

    auto* actor = Cast<Actor>(Form(aRequest.value("actor", 0x14u)));
    if (!actor)
        return Failure("missing crime actor");
    const GamePtr<Actor> pin(actor);
    if (action == "actor_state")
    {
        auto* faction = Cast<TESFaction>(Form(aRequest.value("faction", 0x28170u)));
        return faction ? CrimeReads::State(*actor, *faction, *player) : Failure("missing crime faction");
    }
    if (action == "stealth_meter")
        return CrimeReads::Meter(*actor);
    if (action == "trespass_state")
        return CrimeReads::Trespass(*actor, *player);
    if (action == "set_angry")
    {
        ENGINE_FUNCTION(setAngry, 37463);
        setAngry(actor, aRequest.value("angry", true));
    }
    else if (action == "reset_alarm")
    {
        auto* lists = ProcessLists::Get();
        if (!lists)
            return Failure("no process lists");
        lists->StopCombatAndAlarmOnActor(actor, false);
    }
    else
        return TargetAction(action, aRequest, *actor, *player);
    return CrimeReads::Bounty(*player);
}
} // namespace TestHarness

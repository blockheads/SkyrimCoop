#include <algorithm>
#include <bit>
#include <cmath>
#include <scripts/rules/Body.h>
#include <scripts/rules/Invocation.h>

namespace Coop
{
StageDelivery DecideStageDelivery(const ScriptView& aView, const ScriptAction& aOrder, bool aInTransit)
{
    const auto* member = aView.Member(aOrder.player);
    if (!member || !member->alive || member->body != aOrder.character)
        return StageDelivery::Discard;
    // A deed accepted before departure still runs. Later requests wait for the same living player.
    return aInTransit && member->travelling ? StageDelivery::Wait : StageDelivery::Apply;
}

ScriptCause LocalScript(const ScriptView& aView, std::string_view aEvent)
{
    constexpr uint64_t player = 0xffff00000014;
    auto result = MarkSetup(Invocation(aView, {}, player, 0), aEvent);
    result.timer = UpdateFor(aEvent) != UpdateEvent::None;
    return result;
}

std::optional<BodyDrop> BodySignature::Problem() const
{
    if (states)
        return BodyDrop::State;
    if (result)
        return BodyDrop::Result;
    if (parameters > kBodyArguments)
        return BodyDrop::Arity;
    if (indirect)
        return BodyDrop::Member;
    return {};
}

bool ValidMethod(const BodyMethod& aMethod)
{
    const auto identifier = [](std::string_view text) {
        return !text.empty() && text.size() <= 128 && std::ranges::all_of(text, [](char c) {
            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
        });
    };
    const std::string_view name = aMethod.name;
    if (!aMethod.quest || aMethod.quest >= 0xff000000 || !identifier(aMethod.script) || !identifier(name) ||
        !ScriptMethod{aMethod.script, name}.Helper() || Named(name.substr(0, 2), "On") ||
        Named(name.substr(0, 9), "Fragment_") || aMethod.arguments.size() > kBodyArguments)
        return false;
    for (const auto& arg : aMethod.arguments)
        if (arg.kind > ArgumentKind::Float || (arg.kind == ArgumentKind::Player && arg.bits) ||
            (arg.kind == ArgumentKind::Boolean && arg.bits > 1) ||
            (arg.kind == ArgumentKind::Float && !std::isfinite(std::bit_cast<float>(arg.bits))))
            return false;
    return true;
}

bool ReceivesBody(const ScriptView& aView, const ScriptMember& aPlayer, const ScriptCause& aCause,
                  const BodyMethod& aMethod)
{
    if (aCause.world != aView.world || aCause.departed)
        return false;
    if (aCause.personal)
        return aPlayer.player == aView.local && aCause.line.character == aPlayer.body;
    if (aView.local != aView.host)
        return false;
    // VC01 and the directed transformation both pass one Actor. Only the story cure reaches everyone.
    if (aMethod.quest == kVampireQuest && Named(aMethod.script, "PlayerVampireQuestScript") &&
        Named(aMethod.name, "VampireCure") &&
        aMethod.arguments.size() == 1 && aMethod.arguments.front().kind == ArgumentKind::Player)
        return true;
    if (aCause.line.player == PlayerId{})
        return aPlayer.player == aView.local;
    return aCause.line.player == aPlayer.player && aCause.line.character == aPlayer.body;
}

std::optional<BodyDrop> ScriptInvocation::CheckActor(uint32_t aActor)
{
    const auto* player = ScriptPlayer(*view, aActor);
    if (!player)
        return BodyDrop::Argument;
    if (aActor != 0x14 && cause.line.player == PlayerId{} && !cause.departed && !cause.personal)
    {
        cause.line.player = player->player;
        cause.line.character = player->body;
    }
    if (aActor != 0x14 && (cause.line.player != player->player || cause.line.character != player->body))
        return BodyDrop::Owner;
    return {};
}

uint32_t ShapeChange::Race(ActorLife aOwner, uint32_t aBeast, uint32_t aCurrent, uint32_t aRequested)
{
    if (!aBeast || aBeast >= 0xff000000 || !aCurrent || aCurrent >= 0xff000000)
        return aRequested;
    if (aRequested == aBeast && aCurrent != aBeast)
        *this = {aOwner, aBeast, aCurrent};
    // Until Skyrim has actually changed back, repeated requests must still give the same answer.
    if (owner == aOwner && form == aBeast && aCurrent == aBeast && aRequested != aBeast)
        return original;
    return aRequested;
}

bool ScriptMethod::Equipment() const
{
    return Named(name, "OnEquipped") || Named(name, "OnUnequipped");
}

bool ScriptView::DeliverEquipment(uint32_t aWearer) const
{
    if (const auto* player = ScriptPlayer(*this, aWearer))
        return player->player == local;
    return local == host;
}

bool ScriptMethod::Helper() const
{
    // Base script wrappers include Quest.SetStage and Quest.GetStage on unrelated story quests.
    return !type.empty() && !Named(type, "Quest") && !Named(type, "Form") && !Named(type, "Alias") &&
           !Named(type, "ReferenceAlias") && !Named(type, "LocationAlias");
}

bool ScriptDefinition::Journal() const
{
    return objectives || typed || dialogue || scenes || startEvent != UINT32_MAX;
}

bool ScriptDefinition::InspectAlias() const
{
    return aliases == 1 && !Journal() && !staged;
}

ScriptQuest ScriptDefinition::Record(std::string_view aId, uint32_t aForcedReference) const
{
    return {aId, InspectAlias() && aForcedReference == 0x14, staged, Journal()};
}

bool ScriptDefinition::OriginalRace(std::string_view aName)
{
    // Keep the original race across a transformation. All other object bindings belong to the destination VM.
    return Named(aName, "::CureRace_var");
}

bool BodyRecord(ScriptQuest aQuest)
{
    if (aQuest.journal)
        return false;
    // The lord transformation has stages and extra temporary aliases. It can already be running on load.
    return (aQuest.playerOnly && !aQuest.staged) || Named(aQuest.editorId, "DLC1PlayerVampireQuest");
}
} // namespace Coop

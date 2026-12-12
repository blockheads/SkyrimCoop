#include <algorithm>
#include <scripts/rules/Body.h>
#include <scripts/rules/Invocation.h>

namespace Coop
{
ScriptCause LocalScript(const ScriptView& aView, std::string_view aEvent)
{
    constexpr uint64_t player = 0xffff00000014;
    auto result = MarkSetup(Invocation(aView, {}, player, 0), aEvent);
    result.timer = UpdateFor(aEvent) != UpdateEvent::None;
    return result;
}

bool ReceivesBody(const ScriptView& aView, const ScriptMember& aPlayer,
                  const ScriptCause& aCause, BodyAction aAction)
{
    if (aCause.world != aView.world || aAction == BodyAction::None || aAction > BodyAction::Cure)
        return false;
    if (aCause.personal)
        return aPlayer.player == aView.local && aCause.line.character == aPlayer.body;
    if (aView.local != aView.host || aPlayer.travelling)
        return false;
    // Falion finishes the common cure. Feeding and a directed transformation follow the original life.
    if (aAction == BodyAction::Cure && (aCause.line.quest == kCureQuest || aCause.line.player == PlayerId{}))
        return !aCause.departed;
    if (aCause.line.player == PlayerId{})
        return !aCause.departed && aPlayer.player == aView.local;
    return aCause.line.player == aPlayer.player && aCause.line.character == aPlayer.body;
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

BodyAction ScriptMethod::Vampire() const
{
    if (Named(name, "VampireFeed"))
        return BodyAction::Feed;
    if (Named(name, "VampireChange"))
        return BodyAction::Change;
    if (Named(name, "VampireCure"))
        return BodyAction::Cure;
    return BodyAction::None;
}

bool BodyRecord(std::string_view aEditorId)
{
    return Named(aEditorId, "DLC1PlayerVampireQuest") || Named(aEditorId, "Survival_Main") ||
           Named(aEditorId, "Survival_MainQuest") || Named(aEditorId, "Survival_Hunger") ||
           Named(aEditorId, "Survival_Cold") || Named(aEditorId, "Survival_Exhaustion");
}
} // namespace Coop

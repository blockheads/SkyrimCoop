#include <crime/CrimeCallTypes.h>
#include <crime/rules/Alarms.h>
#include <crime/rules/Punishment.h>

namespace Coop
{
bool UsesPartyRecord(Suspect aWho)
{
    return aWho == Suspect::OtherPlayer;
}

WarningTarget SuspectOfWarning(Suspect aWho)
{
    if (aWho == Suspect::Here)
        return WarningTarget::Original;
    // A departed target must never make 16120 take the local player's items instead.
    return aWho == Suspect::OtherPlayer ? WarningTarget::Thief : WarningTarget::Departed;
}

WarningTarget Warned(bool aPlayerSlot, bool aThief, bool aDeparted)
{
    if (!aPlayerSlot)
        return WarningTarget::Original;
    if (aDeparted)
        return WarningTarget::Departed;
    return aThief ? WarningTarget::Thief : WarningTarget::Original;
}

bool AnnouncesBounty(const BountyEvent& aEvent)
{
    return aEvent.host && aEvent.playing && aEvent.byPlayer && aEvent.line.gold && aEvent.line.faction &&
           !aEvent.temporary;
}

bool RunsPunishment(bool aHost, bool aPlaying, uint32_t aFaction)
{
    // All accepted guard choices, including guests', run in the host dialogue.
    return aHost && aPlaying && aFaction;
}

bool JailBegan(uint32_t aFaction, uint32_t aJailFaction, int32_t aSentence)
{
    return aFaction && aJailFaction == aFaction && aSentence > 0;
}

std::vector<ActorLife> PaidFighters(std::span<const GuardFacts> aGuards)
{
    std::vector<ActorLife> fighters;
    for (const auto& guard : aGuards)
        if (!guard.player && guard.sameFaction && guard.fightsPlayer)
            fighters.push_back(guard.body);
    return fighters;
}

SettleStep SettleFighter(Suspect aWho)
{
    switch (aWho)
    {
    case Suspect::Here:
        // Skyrim's own settlement ends the local player's fight.
        return SettleStep::Reset;
    case Suspect::OtherPlayer:
        return SettleStep::StopAndReset;
    case Suspect::Missing:
    case Suspect::Npc:
        break;
    }
    return SettleStep::Leave;
}

SentencePlan PlanSentence(bool aSession, bool aHost, bool aPlaying, int32_t aBounty)
{
    if (!aSession)
        return {true, false};
    if (!aHost || !aPlaying)
        return {};
    return {true, aBounty > 0};
}

bool LosesProgress(const ServedTime& aServed)
{
    return aServed.bounty > 0;
}

SeizurePlan PlanSeizure(const SeizureFacts& aFacts)
{
    if (aFacts.recipient == WarningTarget::Departed)
        return {};
    const bool guest = aFacts.recipient == WarningTarget::Thief;
    if (!aFacts.session || (!guest && !aFacts.sentencing))
        return {true, false};
    if (!aFacts.host || !aFacts.playing)
        return {};
    // A warning takes one owner's items from the guest. The guest's bag lives in its own game.
    return {!guest, aFacts.destination && (!guest || (aFacts.owner && aFacts.thief != ActorLife{}))};
}

std::vector<Quantity> CollectEvidence(PlayerId aHost, PlayerId aPlayer, ActorLife aBody, const Confiscation& aOrder,
                                      const Bag& aBag)
{
    // Skyrim already took the host's own items.
    if (aPlayer == aHost || (aOrder.thief != ActorLife{} && aOrder.thief != aBody))
        return {};
    std::vector<Quantity> taken;
    for (const auto& [item, count] : aBag)
        if (count > 0 && Evidence(item, aOrder.owner))
            taken.push_back({item, count});
    return taken;
}

ReturnProgress CountReturned(int32_t aRequested, int32_t aMoved)
{
    // A crossing spend or another confiscation can have consumed some or all of this key.
    if (!aMoved)
        return {0, aRequested != 0};
    return {aMoved < aRequested ? aRequested - aMoved : 0, false};
}
} // namespace Coop

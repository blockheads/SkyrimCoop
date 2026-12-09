#include <scripts/PartyRules.h>

#include <EngineNames.h>

namespace PartyRules
{
Share Whose(uint32_t aCause, bool aStory) noexcept
{
    if (IsMirrored(aCause))
        return Share::kHere;
    if (aCause && !aStory)
        return Share::kPlayer; // a lever, fishing, a ride
    return Share::kParty;
}

Share ShareOf(Call aKind, uint32_t aCause, bool aStory, uint32_t aAsked) noexcept
{
    if (aKind == Call::kShow)
        return IsMirrored(aCause) ? Share::kHere : Share::kParty;
    const Share cShare = Whose(aCause, aStory);
    if (cShare == Share::kParty && aKind == Call::kControls && !(aAsked & kMovement))
        return Share::kHere; // fighting, sneaking or menus only: a restriction
    return cShare;
}

void MarkEachPlayer(LocalCall& aCall, uint32_t aCause) noexcept
{
    constexpr uint32_t cThisPlayer = 0x14;
    const uint32_t cPlayer = aCause && !IsMirrored(aCause) ? aCause : cThisPlayer;
    const auto cMark = [cPlayer](LocalValue& aValue) {
        if (auto* pForm = std::get_if<LocalForm>(&aValue); pForm && pForm->FormId == cPlayer)
            pForm->EachPlayer = true;
    };
    cMark(aCall.Self);
    for (LocalValue& argument : aCall.Arguments)
        cMark(argument);
}

uint32_t SubjectOf(const Reach& acReach, std::optional<uint32_t> aSelf, const std::vector<uint32_t>& acArguments) noexcept
{
    if (acReach.Argument)
        return *acReach.Argument < acArguments.size() ? acArguments[*acReach.Argument] : 0;
    return aSelf.value_or(kThisPlayerFormId);
}

Routing RouteOf(const CallFacts& acFacts) noexcept
{
    const Call cKind = acFacts.Reach.Kind;
    if (!acFacts.EngineNative || IsMirrored(acFacts.Cause))
        return {};
    // Enable, Disable: the world's only on the host's created references; elsewhere a guest's own, as before.
    if (acFacts.Reach.OnCreated && !acFacts.CreatedObject)
        return {};
    // A guest's script creating a reference: the host's game makes it, the script gets the host's (piece 7).
    if (cKind == Call::kCreate)
        return acFacts.Guest && !acFacts.OwnQuest && !acFacts.SystemObject ? Routing{.To = Destination::kHost, .Original = false, .Reply = true}
                                                                          : Routing{};
    // A system quest's instance acts for this game's player only; its world changes are still the host's to make.
    if (acFacts.InSystemQuest)
        return acFacts.Guest && cKind == Call::kWorld && !acFacts.OwnQuest && !acFacts.SystemObject
                   ? Routing{.To = Destination::kHost, .Original = false}
                   : Routing{};
    if (acFacts.Guest && cKind == Call::kWorld && !acFacts.OwnQuest && !acFacts.SystemObject)
        return {.To = Destination::kHost, .Original = false};
    // A world object's timer polling "the player" (a word wall): its questions and its screen are the party's, as a timer
    // with no player's are (papyrus-guest-scripts.md, "Vanilla timers that name the player"). A body's stay its own.
    const bool cPartyTimer = acFacts.Timer && acFacts.Hosting && !acFacts.Body && !acFacts.InSystemQuest;
    // A guest's own question that only its game can answer (a sight, from its camera): asked there, the script waiting,
    // so a one-off read acts on the real answer. A polling timer's are the party's, below.
    if (cKind == Call::kQuestion && acFacts.Hosting && acFacts.GuestCause && acFacts.Target == Target::kGuestCharacter &&
        acFacts.ReadsPlayer && !cPartyTimer)
        return {.To = Destination::kCauseGame, .Original = false};
    // Where the player is, with no player's action behind it: the party's (rule 3). Only the host's scripts.
    if (cKind == Call::kQuestion && acFacts.Hosting && acFacts.PlayerInCall && (!acFacts.Cause || cPartyTimer))
        return {.Ask = true};
    if (cKind == Call::kScreen && !acFacts.Modal && !acFacts.Startup && cPartyTimer)
        return {.To = Destination::kEveryGame, .Mark = true, .MarkFor = acFacts.Cause};
    // A cast runs where its script does: its projectile reaches the others (CombatService), its effect on a guest's
    // character is the host's verdict (MagicTarget's world cast; traps.md). Never the screen's.
    if (cKind == Call::kCast)
        return {};
    // A menu on another actor a player's action asked for (a line's barter or trade): its picker's game opens it, the
    // host's own player's too, through the host's rule (sync/dialogue/PickerMenus.h).
    if (cKind == Call::kPlayerMenu && acFacts.Hosting && (acFacts.GuestCause || acFacts.Cause == kThisPlayerFormId))
        return {.To = Destination::kPicker, .Original = false};
    // A player's progression: any script's but a body's, or only the story's (dragonborn.md). Only the host's scripts.
    const Progress& cProgress = acFacts.Reach.Progress;
    if (cKind == Call::kProgress && acFacts.Hosting && acFacts.Target != Target::kNone && !acFacts.Body &&
        (cProgress.AnyScript || Whose(acFacts.Cause, acFacts.Story) == Share::kParty))
    {
        if (acFacts.Target == Target::kThisPlayer)
            return {.To = Destination::kEveryGame, .Mark = true, .MarkFor = acFacts.TargetId};
        return {.To = Destination::kEveryGame, .Original = cProgress.OnCopy, .ThisPlayer = true, .Mark = true, .MarkFor = acFacts.TargetId};
    }
    // A player's body moved, posed or driven: the story's on every game, each on its own player; a guest's moment on its
    // own game (cutscenes.md step 2). Never a copy here: its owner moves it.
    if (cKind == Call::kBody && acFacts.Target != Target::kNone && !acFacts.Body)
    {
        if (acFacts.Hosting && Whose(acFacts.Cause, acFacts.Story) == Share::kParty)
        {
            if (acFacts.Target == Target::kThisPlayer)
                return {.To = Destination::kEveryGame, .Mark = true, .MarkFor = acFacts.TargetId};
            return {.To = Destination::kEveryGame, .Original = false, .ThisPlayer = true, .Mark = true, .MarkFor = acFacts.TargetId};
        }
        if (acFacts.GuestCause && acFacts.Target == Target::kGuestCharacter)
            return {.To = Destination::kCauseGame, .Original = false};
    }
    // A guest's Papyrus MoveTo on a non-player reference (an NPC or shared world ref): the host moves it for everyone.
    if (acFacts.Guest && cKind == Call::kBody && acFacts.Reach.Move && acFacts.Target == Target::kNone &&
        !acFacts.OwnQuest && !acFacts.InOwnQuest && !acFacts.SystemObject && !acFacts.Startup && !acFacts.InSystemQuest)
        return {.To = Destination::kHost, .Original = false};
    // Startup lifecycle UI stays local even with a guest cause; modal boxes (52269/442726) broadcast from the host's story only.
    if (acFacts.Startup && (cKind == Call::kControls || cKind == Call::kScreen))
        return {};
    if (cKind == Call::kControls || cKind == Call::kScreen || cKind == Call::kShow)
    {
        const bool cLocalOnly =
            cKind != Call::kShow && (acFacts.Body || acFacts.InOwnQuest || (acFacts.Modal && !acFacts.Hosting));
        const Share cWhose = Whose(acFacts.Cause, acFacts.Story);
        if (!cLocalOnly && (cKind == Call::kShow ? ShareOf(cKind, acFacts.Cause, acFacts.Story, 0) : cWhose) == Share::kParty)
            return {.To = Destination::kEveryGame, .Mark = cWhose == Share::kParty, .MarkFor = acFacts.Cause};
    }
    // On the player, or its screen (a message box, an image-space modifier), in a script a guest's action ran: that
    // guest's game runs it (rule 2; cutscenes.md, a player's moment).
    if (acFacts.GuestCause && (acFacts.PlayerNative || cKind == Call::kControls || cKind == Call::kScreen))
        return {.To = Destination::kCauseGame, .Original = false};
    return {};
}

std::optional<uint32_t> AskedPlayer(const std::vector<Asked>& acPlayers) noexcept
{
    std::optional<uint32_t> nearest;
    float nearestDistance = 0.f;
    for (const Asked& cAsked : acPlayers)
        if (cAsked.Distance && (!nearest || *cAsked.Distance < nearestDistance))
        {
            nearest = cAsked.Player;
            nearestDistance = *cAsked.Distance;
        }
    if (nearest)
        return nearest;
    for (const Asked& cAsked : acPlayers)
        if (cAsked.InPlace)
            return cAsked.Player;
    return std::nullopt;
}

std::vector<uint32_t> PlayersToAsk(bool aYesNo, std::optional<uint32_t> aPicked, const std::vector<uint32_t>& acGuests) noexcept
{
    if (!aYesNo)
        return {aPicked.value_or(kThisPlayerFormId)};
    std::vector<uint32_t> players{kThisPlayerFormId};
    players.insert(players.end(), acGuests.begin(), acGuests.end());
    return players;
}

bool LearnsSystemQuest(uint32_t aCallee, uint32_t aCallerQuest, bool aCallerOnPlayer, bool aCallerSystem, bool aCalleeOwn) noexcept
{
    return aCallee && aCallee != aCallerQuest && !aCalleeOwn && (aCallerOnPlayer || aCallerSystem);
}

bool IsQuestScriptFunction(std::string_view aClass) noexcept
{
    for (const std::string_view cBase : {"Quest", "Form", "Alias", "ReferenceAlias", "LocationAlias", "ScriptObject"})
        if (SameName(aClass, cBase))
            return false;
    return !aClass.empty();
}

Routing RouteOfSystemCall(uint32_t aCause, bool aStory, bool aGuestCause, bool aHosting, bool aReturnsValue) noexcept
{
    switch (Whose(aCause, aStory))
    {
    case Share::kHere: return {};
    case Share::kPlayer:
        if (aGuestCause && aHosting)
            return {.To = Destination::kCauseGame, .Original = false};
        return {};
    case Share::kParty:
        if (!aHosting || aReturnsValue)
            return {};
        // Run for a guest (the story it set going), the original names its character: here on this game's player.
        if (aGuestCause)
            return {.To = Destination::kEveryGame, .Original = false, .ThisPlayer = true, .Mark = true, .MarkFor = aCause};
        return {.To = Destination::kEveryGame, .Mark = true, .MarkFor = aCause};
    }
    return {};
}

LocalCall ForPicker(LocalCall aCall, const Reach& acReach) noexcept
{
    if (!acReach.Force)
        return aCall;
    if (aCall.Arguments.size() <= *acReach.Force)
        aCall.Arguments.resize(*acReach.Force + 1u);
    aCall.Arguments[*acReach.Force] = true;
    return aCall;
}

LocalCall OnThisPlayer(LocalCall aCall) noexcept
{
    const auto cOwn = [](LocalValue& aValue) {
        if (auto* pForm = std::get_if<LocalForm>(&aValue); pForm && pForm->EachPlayer)
            *pForm = LocalForm{0x14};
    };
    cOwn(aCall.Self);
    for (LocalValue& argument : aCall.Arguments)
        cOwn(argument);
    return aCall;
}

void ControlHolds::Take(uint32_t aHolder, uint32_t aFlags) noexcept
{
    m_holds[aHolder] |= aFlags;
}

uint32_t ControlHolds::GiveBack(uint32_t aHolder, uint32_t aFlags) noexcept
{
    if (const auto it = m_holds.find(aHolder); it != m_holds.end())
        it->second &= ~aFlags;
    uint32_t flags = aFlags;
    for (const auto& [cHolder, cHeld] : m_holds)
        if (cHolder != aHolder)
            flags &= ~cHeld;
    return flags;
}

std::vector<ControlHolds::Returned> ControlHolds::Leave(std::optional<uint32_t> aHolder) noexcept
{
    std::vector<Returned> returned;
    for (auto it = m_holds.begin(); it != m_holds.end();)
    {
        const bool cLeaves = it->first != kThisGame && (!aHolder || it->first == *aHolder);
        if (cLeaves && it->second)
            returned.push_back({it->first, it->second, 0, false});
        it = cLeaves ? m_holds.erase(it) : std::next(it);
    }
    const uint32_t cStillHeld = Held();
    for (auto& r : returned)
    {
        r.Free = r.Held & ~cStillHeld;
        r.NoneElse = !cStillHeld;
    }
    return returned;
}

uint32_t ControlHolds::Held() const noexcept
{
    uint32_t held = 0;
    for (const auto& [cHolder, cHeld] : m_holds)
        held |= cHeld;
    return held;
}

void LatentCopies::Sent(uint32_t aSource, uint32_t aKey) noexcept
{
    m_queued[aSource].push_back({aKey, std::nullopt});
}

std::optional<LocalValue> LatentCopies::Started(uint32_t aSource, uint32_t aStack) noexcept
{
    const auto it = m_queued.find(aSource);
    if (it == m_queued.end() || it->second.empty())
        return std::nullopt;
    const Queued call = std::move(it->second.front());
    it->second.erase(it->second.begin());
    if (call.Result)
        return call.Result;
    m_waiting[{aSource, call.Key}] = aStack;
    return std::nullopt;
}

std::optional<uint32_t> LatentCopies::Ended(uint32_t aSource, uint32_t aKey, const LocalValue& acResult) noexcept
{
    if (const auto it = m_waiting.find({aSource, aKey}); it != m_waiting.end())
    {
        const uint32_t cStack = it->second;
        m_waiting.erase(it);
        return cStack;
    }
    if (const auto it = m_queued.find(aSource); it != m_queued.end())
        for (Queued& call : it->second)
            if (call.Key == aKey)
                call.Result = acResult;
    return std::nullopt;
}

void LatentCopies::Returned(uint32_t aStack) noexcept
{
    std::erase_if(m_waiting, [aStack](const auto& acEntry) { return acEntry.second == aStack; });
}

void LatentCopies::Left(uint32_t aSource) noexcept
{
    m_queued.erase(aSource);
    std::erase_if(m_waiting, [aSource](const auto& acEntry) { return acEntry.first.first == aSource; });
}

EnableControls EnableFor(uint32_t aFree, bool aNoneElse) noexcept
{
    return {(aFree & kMovement) != 0, (aFree & kFighting) != 0, aNoneElse, (aFree & kLooking) != 0,
            (aFree & kSneaking) != 0, (aFree & kMainFour) != 0, aNoneElse, aNoneElse};
}
} // namespace PartyRules

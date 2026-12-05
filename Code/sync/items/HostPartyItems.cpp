#include <characters/HostCharacters.h>
#include <items/HostItemsGame.h>
#include <items/HostPartyItems.h>
#include <core/HostPlayers.h>
#include <core/HostChat.h>
#include <core/HostRouter.h>

#include <items/PartyItems.h>
#include <items/ContainerTransfers.h>
#include <Messages/ContainerTransferRequest.h>
#include <Messages/NotifyChatMessageBroadcast.h>
#include <Messages/Relayed.h>
#include <Messages/RequestInventoryChanges.h>

#include <random>

HostPartyItems::HostPartyItems(const HostPlayers& acPlayers, const HostCharacters& acCharacters, const HostItemsGame& acGame) noexcept
    : m_players(acPlayers), m_characters(acCharacters), m_game(acGame)
{
}

void HostPartyItems::Send() const noexcept
{
    if (!m_game.ReadPartyItems)
        return;
    NotifyPartyItems items;
    items.Items = m_game.ReadPartyItems();
    for (Inventory::Entry& item : items.Items)
        item.ExtraWorn = item.ExtraWornLeft = false;
    m_players.SendToAll(items);
}

bool HostPartyItems::Change(const RequestInventoryChanges& acFound, ConnectionId_t aSender, bool aInFinderPack) noexcept
{
    // A key or the story's gift: its finder's own, as any item; every other player gets its own copy.
    if (acFound.Item.Count > 0 && !acFound.Drop && !acFound.Item.ExtraName.starts_with(PartyItems::cTag) && m_game.ItemFormType &&
        m_characters.IsPlayerCharacter(acFound.SessionId) && (aSender == m_players.Host() || m_characters.OwnerOf(acFound.SessionId) == aSender) &&
        PartyItems::KindOf(acFound.Item.BaseId.BaseId, m_game.ItemFormType(acFound.Item.BaseId), acFound.Item.IsQuestItem, acFound.StoryGiven,
                           acFound.AliasHeld) == PartyItems::Arrival::Copy)
    {
        Gift(acFound);
        return false;
    }
    // A guest's plain arrival: the party's when the rule says so (its finder renames its own, Converted below).
    RequestInventoryChanges acRequest = acFound;
    int32_t converted = 0;
    const bool cGuestArrival = aSender != m_players.Host() && acFound.Item.Count > 0 && !acFound.Drop &&
                               !acFound.Item.ExtraName.starts_with(PartyItems::cTag) && m_characters.OwnerOf(acFound.SessionId) == aSender;
    if (cGuestArrival && !acFound.NewPartyItem && m_game.ItemFormType &&
        PartyItems::ArrivesAsParty(acFound.Item.BaseId.BaseId, m_game.ItemFormType(acFound.Item.BaseId), acFound.Item.IsQuestItem,
                                   acFound.StoryGiven, acFound.AliasHeld) &&
        acFound.Item.BaseId != Payloads::PartyGold::kGold)
    {
        acRequest.NewPartyItem = true;
        if (!acFound.Item.IsQuestItem && m_game.ItemName)
        {
            acRequest.Item.ExtraName = PartyItems::Tagged(acFound.Item.ExtraName, m_game.ItemName(acFound.Item.BaseId));
            acRequest.Item.ExtraWorn = acRequest.Item.ExtraWornLeft = false;
            converted = aInFinderPack ? acFound.Item.Count : 0;
        }
    }
    const bool cGold = acRequest.Item.BaseId == Payloads::PartyGold::kGold;
    if ((!cGold && (!PartyItems::IsParty(acRequest.Item) || !m_game.ReadPartyItem)) || !m_characters.IsPlayerCharacter(acRequest.SessionId))
        return false;
    // The refused drop's item coming back to its dropper (HostItems::Make): nothing changed.
    const ConnectionId_t cHost = m_players.Host();
    if (const auto it = m_refused.find({aSender, acRequest.Item.BaseId.LogFormat()});
        it != m_refused.end() && aSender != cHost && acRequest.Item.Count > 0 && !acRequest.Drop)
    {
        if ((it->second -= acRequest.Item.Count) <= 0)
            m_refused.erase(it);
        return true;
    }
    // A guest changes only its own player's; the host's scripts any player's (rule 2: a guest's copy).
    const ConnectionId_t cChanger = m_characters.OwnerOf(acRequest.SessionId);
    if (aSender != cHost && cChanger != aSender)
        return true;
    // The host's player's own change is in its inventory already (an arrival renamed where it is).
    const bool cApply = acRequest.SessionId != m_characters.PlayerCharacterOf(cHost);
    // The engine shows its own player's change; a host script's on a guest's character no game showed.
    const ConnectionId_t cShownThere = cChanger == aSender ? cChanger : 0;
    if (cGold)
    {
        // Income is every player's, a spend only its player's (inventory-changes.md, "Gold"). The changer's own game
        // has it already; a host script's change on a guest's copy, no player yet.
        // The host's copy of a guest at once: its engine judges a fine or a line's gold on it next.
        if (aSender != cHost && m_game.AddCopyGold)
            m_game.AddCopyGold(acRequest.SessionId, acRequest.Item.Count);
        NotifyPartyGold notify;
        notify.Added = acRequest.Item.Count;
        if (notify.Added > 0)
            m_players.SendToOthers(notify, cShownThere);
        else if (notify.Added < 0 && !cShownThere)
            m_players.SendTo(cChanger, notify);
        if (acRequest.Item.Count < 0)
            TellSpent(cChanger, -acRequest.Item.Count);
        return true;
    }
    if (cApply)
    {
        // A guest's drop of its mirror: the host's player drops the real one where it stands, alias and all.
        std::optional<GameId> dropped;
        if (acRequest.Drop && acRequest.Item.Count < 0 && aSender != cHost && m_game.DropPartyItem)
            dropped = m_game.DropPartyItem(acRequest.Item, acRequest.SessionId);
        if (dropped)
            m_dropped[{aSender, acRequest.Item.BaseId.LogFormat()}] = *dropped;
        if (dropped && *dropped == GameId{})
        {
            // Refused: the dropper gets its drop back (HostItems::Make), the party's count unchanged.
            m_refused[{aSender, acRequest.Item.BaseId.LogFormat()}] -= acRequest.Item.Count;
            return true;
        }
        // A guest's own sale or give (a host script's move of a copy's mirror already moved it in the host's game).
        const auto cPut = aSender != cHost && !dropped ? PutWhereMoved(acRequest) : std::nullopt;
        if (!dropped && !cPut && !(aSender != cHost && TookWhereMoved(acRequest)))
            m_game.AddPartyItem(acRequest.Item);
        // The target gone (the merchant unloaded): the real stack stays, every player's mirror back with the count.
    }
    NotifyPartyItem notify;
    notify.Item = acRequest.Item;
    // A quest item's holder tags its own stack in place; every other player's copy is named with the tag.
    if (notify.Item.IsQuestItem && notify.Item.ExtraName.empty() && m_game.ItemName)
        notify.Item.ExtraName = PartyItems::Tagged("", m_game.ItemName(notify.Item.BaseId));
    notify.Item.Count = m_game.ReadPartyItem(notify.Item);
    notify.Item.ExtraWorn = notify.Item.ExtraWornLeft = false;
    notify.Wear = acRequest.Wear && acRequest.NewPartyItem && acRequest.Item.Count > 0;
    if (cShownThere)
    {
        notify.Converted = converted;
        m_players.SendTo(cShownThere, notify);
        notify.Converted = 0;
    }
    notify.Shown = acRequest.Item.Count;
    m_players.SendToOthers(notify, cShownThere);
    if (acRequest.NewPartyItem && acRequest.Item.Count > 0)
    {
        ConnectionId_t finder = cChanger;
        if (const auto it = m_finders.find(acRequest.Item.BaseId); it != m_finders.end())
        {
            if (aSender == cHost)
                finder = it->second;
            m_finders.erase(it);
        }
        TellFound(acRequest, finder);
    }
    return true;
}

// A guest's mirror sold or given to a host's NPC: the host's player's real stack goes there, alias and all, through the
// container put (HostEngine::TransferContainer).
std::optional<bool> HostPartyItems::PutWhereMoved(const RequestInventoryChanges& acRequest) const noexcept
{
    if (!acRequest.MovedToActor || acRequest.Drop || acRequest.Item.Count >= 0 || !m_game.TransferContainer ||
        m_characters.IsPlayerCharacter(acRequest.MovedToActor) || m_characters.OwnerOf(acRequest.MovedToActor) != m_players.Host())
        return std::nullopt;
    ContainerTransferRequest put;
    put.ContainerActorId = acRequest.MovedToActor;
    put.Item = ContainerTransfers::Stack(acRequest.Item);
    // One list at a time (the party put finds one): the rest, until nothing more moves.
    int32_t moved = 0;
    while (moved < -acRequest.Item.Count)
    {
        put.Item.Count = acRequest.Item.Count + moved;
        const int32_t cNow = -m_game.TransferContainer(put, acRequest.SessionId).Count;
        if (cNow <= 0)
            break;
        moved += cNow;
    }
    return moved != 0;
}

// A guest's purchase of the party's item from a host's NPC: the host's player takes the real stack from that merchant,
// alias and all (HostEngine::TransferContainer's alias move); true when the host's player has it so.
bool HostPartyItems::TookWhereMoved(const RequestInventoryChanges& acRequest) const noexcept
{
    if (!acRequest.MovedFromActor || acRequest.Drop || acRequest.Item.Count <= 0 || !m_game.TransferContainer ||
        m_characters.IsPlayerCharacter(acRequest.MovedFromActor) || m_characters.OwnerOf(acRequest.MovedFromActor) != m_players.Host())
        return false;
    ContainerTransferRequest take;
    take.ContainerActorId = acRequest.MovedFromActor;
    take.Item = ContainerTransfers::Stack(acRequest.Item);
    const Inventory::Entry cMoved = m_game.TransferContainer(take, acRequest.SessionId);
    // Taken off the merchant but not to the host's player (no alias): the party's count rises here as before.
    return cMoved.Count > 0 && cMoved.IsQuestItem;
}

void HostPartyItems::Gift(const RequestInventoryChanges& acFound) const noexcept
{
    const ConnectionId_t cFinder = m_characters.OwnerOf(acFound.SessionId);
    NotifyItemGift gift;
    gift.Item = acFound.Item;
    gift.Item.ExtraWorn = gift.Item.ExtraWornLeft = false;
    gift.TopUp = m_game.ItemFormType(acFound.Item.BaseId) == PartyItems::cKeyFormType;
    gift.Wear = acFound.Wear;
    m_players.SendToOthers(gift, cFinder);
    TellFound(acFound, cFinder);
}

void HostPartyItems::TellSpent(ConnectionId_t aPlayer, int32_t aGold) const noexcept
{
    static std::mt19937 s_random{std::random_device{}()};
    NotifyChatMessageBroadcast line;
    line.MessageType = kSystemMessage;
    line.ChatMessage = ChatText(std::format("{} {} {} gold", m_players.PlayerNameOf(aPlayer), cSpendWords[s_random() % cSpendWords.size()], aGold));
    m_players.SendToAll(line);
}

// "Lydia found Lucan's Claw for the party".
void HostPartyItems::TellFound(const RequestInventoryChanges& acRequest, ConnectionId_t aPlayer) const noexcept
{
    const std::string cName = acRequest.Item.ExtraName.starts_with(PartyItems::cTag)
                                  ? acRequest.Item.ExtraName.substr(PartyItems::cTag.size())
                                  : (m_game.ItemName ? m_game.ItemName(acRequest.Item.BaseId) : std::string());
    NotifyChatMessageBroadcast line;
    line.MessageType = kSystemMessage;
    line.ChatMessage = ChatText(acRequest.StoryGiven ? std::format("The party received {}", cName)
                                                     : std::format("{} found {} for the party", m_players.PlayerNameOf(aPlayer), cName));
    m_players.SendToAll(line);
}

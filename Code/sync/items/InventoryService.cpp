#include <core/ItemsParts.h>
#include <items/InventoryService.h>
#include <GameClock.h>
#include <animation/GraphStream.h>
#include <items/EquipmentRepair.h>
#include <core/PlayerProgressEvent.h>
#include <ports/IPlayerBridge.h>

#include <Structs/ItemMessages.h>

#include <core/UpdateEvent.h>
#include <items/InventoryChangeEvent.h>
#include <items/EquipmentChangeEvent.h>
#include <core/DisconnectedEvent.h>
#include <items/ItemsChangedEvent.h>
#include <characters/ReferenceLoadedEvent.h>
#include <items/WornResetEvent.h>
#include <core/CopyRecords.h>
#include <Structs/ItemsPart.h>

#include <core/World.h>
#include <ports/IActorBridge.h>
#include <ports/IFormBridge.h>
#include <items/Overrides.h>
#include <items/PartyItems.h>
#include <set>
#include <core/LocalComponent.h>
#include <animation/RemoteAnimationComponent.h>
#include <core/RemoteComponent.h>
#include <core/SessionIds.h>
#include <core/FormIdComponent.h>
#include <characters/WaitingFor3D.h>
#include <core/FormIds.h>
#include <core/Profile.h>

InventoryService::InventoryService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport,
                                    IActorBridge& aActorBridge, IFormBridge& aFormBridge, CopyRecords& aRecords) noexcept
    : m_world(aWorld)
    , m_dispatcher(aDispatcher)
    , m_transport(aTransport)
    , m_actorBridge(aActorBridge)
    , m_formBridge(aFormBridge)
    , m_records(aRecords)
{
    m_records.Register(
        RecordKind::kItems,
        [this](uint32_t aId, const std::string& acBytes) {
            ApplyItems(aId, acBytes);
            return std::vector<uint32_t>{};
        },
        [this](uint32_t aFormId) -> std::optional<std::string> { return Wire::ToBytes(ItemsParts::Of(ReadItems(aFormId))); });
    Listen<UpdateEvent, &InventoryService::OnUpdate>(m_connections, m_dispatcher, this);
    Listen<InventoryChangeEvent, &InventoryService::OnInventoryChangeEvent>(m_connections, m_dispatcher, this);
    Listen<EquipmentChangeEvent, &InventoryService::OnEquipmentChangeEvent>(m_connections, m_dispatcher, this);
    Listen<ItemsChangedEvent, &InventoryService::OnItemsChanged>(m_connections, m_dispatcher, this);
    Listen<ReferenceLoadedEvent, &InventoryService::OnReferenceLoaded>(m_connections, m_dispatcher, this);
    Listen<WornResetEvent, &InventoryService::OnWornReset>(m_connections, m_dispatcher, this);
    Listen<NotifyInventoryChanges, &InventoryService::OnNotifyInventoryChanges>(m_connections, m_dispatcher, this);
    Listen<NotifyPartyGold, &InventoryService::OnNotifyPartyGold>(m_connections, m_dispatcher, this);
    Listen<NotifyPartyItem, &InventoryService::OnNotifyPartyItem>(m_connections, m_dispatcher, this);
    Listen<NotifyPartyItems, &InventoryService::OnNotifyPartyItems>(m_connections, m_dispatcher, this);
    Listen<NotifyItemGift, &InventoryService::OnNotifyItemGift>(m_connections, m_dispatcher, this);
    Listen<DisconnectedEvent, &InventoryService::OnDisconnected>(m_connections, m_dispatcher, this);
    Listen<&InventoryService::OnSpawnItemsApplied>(m_connections, m_world.on_destroy<WaitingFor3D>(), this);
}

InventoryService::~InventoryService() noexcept
{
    m_records.Register(RecordKind::kItems, {});
}

void InventoryService::OnUpdate(const UpdateEvent& acUpdateEvent) noexcept
{
    PROFILE_ZONE("InventoryService::OnUpdate");
    DeclareChanges();
    for (auto it = m_waiting3D.begin(); it != m_waiting3D.end();)
    {
        const uint32_t cId = *it;
        const uint32_t cFormId = Utils::GetFormIdBySessionId(cId);
        if (cFormId && m_actorBridge.IsActorCopy(cFormId) && !m_actorBridge.ActorHas3D(cFormId))
        {
            ++it;
            continue;
        }
        it = m_waiting3D.erase(it);
        if (cFormId)
            m_records.ApplyAgain(cId, RecordKind::kItems);
    }
    for (auto it = m_unsettled.begin(); it != m_unsettled.end();)
    {
        auto& [since, last] = it->second;
        since += acUpdateEvent.Delta;
        last += acUpdateEvent.Delta;
        const uint32_t cId = it->first;
        if (since >= kGiveUp)
        {
            spdlog::warn("InventoryService: copy {:X}'s worn set did not settle in {} s", cId, kGiveUp);
            it = m_unsettled.erase(it);
            continue;
        }
        ++it;
        if (last >= kRetry)
        {
            last = 0.0;
            m_records.ApplyAgain(cId, RecordKind::kItems); // may erase cId from m_unsettled: it is past already
        }
    }
    RunNakedNPCBugChecks();
}

void InventoryService::OnInventoryChangeEvent(const InventoryChangeEvent& acEvent) noexcept
{
    Touch(acEvent.FormId);
    // An actor's items reach its copies as its part; a player character's change still goes to the host for the party's
    // gold and items (HostPartyItems: the host's scripts may change a guest's copy).
    const bool cPlayer = acEvent.FormId == m_world.ctx().at<IPlayerBridge&>().GetPlayerFormId() || m_actorBridge.IsOtherPlayer(acEvent.FormId);
    if (!m_transport.IsConnected() || !cPlayer)
        return;

    const auto cEntity = m_world.GetActorIndex().ByForm(acEvent.FormId);
    if (cEntity == entt::null)
        return;

    RequestInventoryChanges request;
    request.Item = acEvent.Item;
    request.Drop = acEvent.Drop;
    request.UpdateClients = acEvent.UpdateClients;

    std::optional<uint32_t> sessionIdRes = Utils::GetSessionId(cEntity);
    if (!sessionIdRes.has_value())
    {
        spdlog::error("{}: : failed to find session id, target form id: {:X}, item id: {:X}, count: {}", __FUNCTION__, acEvent.FormId, acEvent.Item.BaseId.BaseId, acEvent.Item.Count);
        return;
    }
    request.SessionId = sessionIdRes.value();

    // An item arriving on a player: the host's game decides what it is (PartyItems::KindOf). Its own player's and copies'
    // party items are renamed here; a guest's is sent plain, with what it saw, renamed when the host says so.
    const uint32_t cItemId = ToGame(acEvent.Item.BaseId);
    const bool cArrival = !acEvent.Drop && acEvent.Item.Count > 0 && !acEvent.Item.ExtraName.starts_with(PartyItems::cTag);
    request.StoryGiven = acEvent.StoryGiven;
    request.AliasHeld = acEvent.AliasHeld;
    request.Wear = cArrival && acEvent.StoryWorn;
    // A party stack sold or given to an actor, or bought back from one: the host moves its real one so (HostPartyItems).
    if (acEvent.MovedWith && PartyItems::IsParty(acEvent.Item))
        request.MovedWithActor = Utils::GetSessionIdByFormId(acEvent.MovedWith).value_or(0);
    if (cArrival && m_decidesArrival &&
        m_decidesArrival(cItemId, m_formBridge.GetFormType(cItemId), acEvent.Item.IsQuestItem, acEvent.StoryGiven, acEvent.AliasHeld))
    {
        request.NewPartyItem = true;
        request.Item.ExtraName = PartyItems::Tagged(acEvent.Item.ExtraName, m_formBridge.GetFormName(cItemId));
        if (!acEvent.Item.IsQuestItem)
            request.Item.ExtraWorn = request.Item.ExtraWornLeft = false;
        RenameAsParty(acEvent.FormId, acEvent.Item, request.Item.ExtraName);
    }

    m_transport.Send(request);

    spdlog::info("Sending item request, item: {:X}, count: {}, target object: {:X}{}{}", acEvent.Item.BaseId.BaseId, acEvent.Item.Count,
                 acEvent.FormId, request.Item.ExtraName.empty() ? "" : std::format(", name '{}'", request.Item.ExtraName),
                 request.NewPartyItem ? ", a new party item" : "");
}

void InventoryService::OnNotifyInventoryChanges(const NotifyInventoryChanges& acMessage) noexcept
{
    if (acMessage.Drop)
    {
        const uint32_t cActorFormId = Utils::GetFormIdBySessionId(acMessage.SessionId);
        if (cActorFormId == 0 || !m_actorBridge.ActorExists(cActorFormId))
        {
            spdlog::error("{}: could not find actor session id {:X}", __FUNCTION__, acMessage.SessionId);
            return;
        }

        const ScopedInventoryOverride _;

        m_formBridge.ActorDropOrPickUpObject(cActorFormId, acMessage.Item);
        Touch(cActorFormId);
    }
    else
    {
        const uint32_t cObjectFormId = Utils::GetFormIdBySessionId(acMessage.SessionId);
        if (cObjectFormId == 0 || !m_formBridge.FormExists(cObjectFormId))
            return;

        Inventory::Entry item = acMessage.Item;
        const bool cWear = item.ExtraWorn && item.Count > 0; // a host script's EquipItem on this game's actor
        item.ExtraWorn = item.ExtraWornLeft = false;
        {
            const ScopedInventoryOverride _;
            m_formBridge.ObjectAddOrRemoveItem(cObjectFormId, item);
        }
        if (cWear)
        {
            if (const auto cOwn = m_actorBridge.Own(cObjectFormId))
                m_formBridge.ActorWearStack(*cOwn, item);
            else
                spdlog::warn("{}: {:X} is no longer this game's actor: its owner wears item {:X}", __FUNCTION__, cObjectFormId,
                             item.BaseId.LogFormat());
        }
        Touch(cObjectFormId); // silent above: this game's own actor's items part goes out
        if (cObjectFormId == m_world.ctx().at<IPlayerBridge&>().GetPlayerFormId())
            m_dispatcher.trigger(PlayerProgressEvent{});
    }
}

bool InventoryService::ApplyWorn(const CopyActor& acCopy, const Inventory& acWanted) noexcept
{
    const uint32_t cActorFormId = acCopy.FormId();

    // Worn items as (game form id, left hand) on each side.
    const auto worn = [&](const Inventory& acInventory) {
        std::set<std::pair<uint32_t, bool>> items;
        for (const auto& entry : acInventory.Entries)
            if (entry.IsWorn())
                if (const uint32_t cId = ToGame(entry.BaseId))
                    items.insert({cId, entry.ExtraWornLeft});
        return items;
    };
    const auto cWanted = worn(acWanted);
    const auto cEquipment = m_formBridge.GetActorEquipment(cActorFormId);
    // A copy's move to another cell drops its hand spells (docs/re/systems/copy-hand-spells.md).
    const auto& cWantedMagic = acWanted.CurrentMagicEquipment;
    // A spell can stay selected while the hand holds nothing: a loaded copy's hands are read too.
    const bool cLoaded = m_actorBridge.ActorHas3D(cActorFormId);
    const auto holds = [&](const GameId& acSpell, uint32_t aSlot) {
        return !cLoaded || EquipmentRepair::HandHolds(ToGame(acSpell), m_actorBridge.GetEquippedWeaponFormId(cActorFormId, aSlot));
    };
    // A worn weapon or torch in each hand it is held in (a two-hander both): 418622 empties the hands and leaves worn
    // flags. docs/re/systems/hand-slots.md.
    const auto cHandsHoldWorn = [&] {
        if (!cLoaded)
            return true;
        // The left hand held by something else worn: a torch, a left weapon or a left-hand spell.
        bool leftTaken = static_cast<bool>(cWantedMagic.LeftHandSpell);
        for (const auto& [cId, cLeft] : cWanted)
            if (!m_formBridge.IsTwoHandedWeapon(cId) &&
                EquipmentRepair::HandsOf(m_formBridge.GetFormType(cId), cLeft) == EquipmentRepair::kLeftHandBit)
                leftTaken = true;
        for (const auto& [cId, cLeft] : cWanted)
        {
            const uint8_t cHands = EquipmentRepair::HandsOf(m_formBridge.GetFormType(cId), cLeft, m_formBridge.IsTwoHandedWeapon(cId), leftTaken);
            for (uint32_t hand = 0; hand < 2; ++hand)
                if ((cHands & (1u << hand)) && m_actorBridge.GetEquippedWeaponFormId(cActorFormId, hand) != cId)
                    return false;
        }
        return true;
    };
    const auto cHandsAgree = [&](const Inventory& acNow) {
        return cWantedMagic.LeftHandSpell == acNow.CurrentMagicEquipment.LeftHandSpell &&
               cWantedMagic.RightHandSpell == acNow.CurrentMagicEquipment.RightHandSpell &&
               holds(cWantedMagic.LeftHandSpell, 0) && holds(cWantedMagic.RightHandSpell, 1) && cHandsHoldWorn();
    };
    const bool cSameHands = cHandsAgree(cEquipment);
    if (cLoaded && !cHandsHoldWorn())
        spdlog::info("Equipment reconcile {:X}: hands [{:X}, {:X}] hold less than its worn set", cActorFormId,
                     m_actorBridge.GetEquippedWeaponFormId(cActorFormId, 0), m_actorBridge.GetEquippedWeaponFormId(cActorFormId, 1));

    EquipmentRepair::Apply(cWanted, [&] { return worn(m_formBridge.GetActorEquipment(cActorFormId)); }, cSameHands,
        [&] {
            spdlog::info("Equipment reconcile {:X}: reset worn set", cActorFormId);
            m_formBridge.ActorResetEquipment(acCopy, acWanted.CurrentMagicEquipment);
        },
        [&](uint32_t aItemId, bool aLeft) {
            if (!m_formBridge.FormExists(aItemId))
                return;
            for (const auto& cEntry : acWanted.Entries)
                if (ToGame(cEntry.BaseId) == aItemId)
                {
                    CarryForEquip(acCopy, cEntry.BaseId);
                    break;
                }
            m_formBridge.ActorEquipItem(acCopy, aItemId,
                                        EquipmentRepair::EquipSlot(m_formBridge.GetFormType(aItemId), aLeft, m_formBridge.IsTwoHandedWeapon(aItemId)), 1);
        },
        [&](uint32_t aItemId, bool aLeft) {
            if (m_formBridge.FormExists(aItemId))
                m_formBridge.ActorUnequipItem(acCopy, aItemId,
                                              EquipmentRepair::EquipSlot(m_formBridge.GetFormType(aItemId), aLeft, m_formBridge.IsTwoHandedWeapon(aItemId)), 1);
        });
    // The selected shout or power (EquipShout): no worn flag, apart from the worn set.
    const GameId cShout = m_formBridge.GetActorEquipment(cActorFormId).CurrentMagicEquipment.Shout;
    if (cShout != cWantedMagic.Shout)
    {
        if (cWantedMagic.Shout)
            m_formBridge.ActorEquipShout(acCopy, ToGame(cWantedMagic.Shout));
        else
            m_formBridge.ActorUnequipShout(acCopy, ToGame(cShout));
    }
    const Inventory cAfter = m_formBridge.GetActorEquipment(cActorFormId);
    return worn(cAfter) == cWanted && cHandsAgree(cAfter) && cAfter.CurrentMagicEquipment.Shout == cWantedMagic.Shout;
}

Inventory InventoryService::ReadItems(uint32_t aFormId) const noexcept
{
    constexpr uint8_t cLeveledItem = 53; // FormType::LeveledItem: a base container's leveled list, listed as it is
    Inventory items = m_actorBridge.GetActorInventory(aFormId);
    // A player's party stacks stay in (their worn state), counted by the party store; its gold is its own, an item.
    std::erase_if(items.Entries, [&](const Inventory::Entry& acEntry) { return m_formBridge.GetFormType(ToGame(acEntry.BaseId)) == cLeveledItem; });
    return items;
}

void InventoryService::Touch(uint32_t aFormId) noexcept
{
    if (aFormId && m_transport.IsConnected() && !m_actorBridge.IsActorCopy(aFormId))
        m_touched.insert(aFormId);
}

void InventoryService::OnEquipmentChangeEvent(const EquipmentChangeEvent& acEvent) noexcept
{
    Touch(acEvent.ActorId);
}

void InventoryService::OnItemsChanged(const ItemsChangedEvent& acEvent) noexcept
{
    Touch(acEvent.FormId);
}

void InventoryService::OnReferenceLoaded(const ReferenceLoadedEvent& acEvent) noexcept
{
    // A 3D load: hand spells are not equipped again (Actor::Set3D 37178, copy-hand-spells.md), and a living actor's
    // worn set is reset to its base's outfit (TESNPC::InitWornOn3D 24725).
    Refresh(acEvent.FormId);
}

void InventoryService::OnWornReset(const WornResetEvent& acEvent) noexcept
{
    Refresh(acEvent.FormId);
}

void InventoryService::Refresh(uint32_t aFormId) noexcept
{
    if (!m_actorBridge.IsActorCopy(aFormId))
        return Touch(aFormId);
    if (const auto cId = Utils::GetSessionIdByFormId(aFormId))
        m_records.ApplyAgain(*cId, RecordKind::kItems);
}

void InventoryService::DeclareChanges() noexcept
{
    if (m_touched.empty())
        return;
    const auto cTouched = std::exchange(m_touched, {});
    for (const auto cEntity : m_world.view<FormIdComponent, LocalComponent>())
    {
        const uint32_t cFormId = m_world.get<FormIdComponent>(cEntity).Id;
        if (!cTouched.contains(cFormId) || !m_actorBridge.ActorExists(cFormId))
            continue;
        const uint32_t cId = m_world.get<LocalComponent>(cEntity).Id;
        const Inventory cNow = ReadItems(cFormId);
        ItemsPart held;
        const RecordPart* cpHeld = m_records.Find(cId, RecordKind::kItems);
        if (!cpHeld || !Wire::FromBytes(cpHeld->Bytes, held))
        {
            m_records.Declare(cId, RecordKind::kItems, Wire::ToBytes(ItemsParts::Of(cNow)));
            continue;
        }
        if (const auto cChange = ItemsParts::Change(held, cNow))
        {
            spdlog::debug("Items of {:X}: {} stacks changed", cFormId, cChange->Items.Entries.size());
            m_records.Declare(cId, RecordKind::kItems, Wire::ToBytes(*cChange));
        }
    }
}

void InventoryService::ApplyItems(uint32_t aId, const std::string& acBytes) noexcept
{
    const uint32_t cFormId = Utils::GetFormIdBySessionId(aId);
    ItemsPart part;
    // Not a copy here, or its 3D not in yet: applied once it is (m_waiting3D; a new copy's at its first 3D, CharacterService).
    const auto cCopy = m_actorBridge.Copy(cFormId);
    if (!cCopy || !Wire::FromBytes(acBytes, part))
        return;
    if (!m_actorBridge.ActorHas3D(cFormId))
    {
        m_waiting3D.insert(aId);
        return;
    }
    const Inventory cHeld = ReadItems(cFormId);
    // A player's party stacks are the party store's (party-items.md): its copy keeps the ones it holds.
    const bool cPlayer = m_actorBridge.IsOtherPlayer(cFormId);
    // Each item's count and its stacks with extra data, worn flags aside: the wearing is ApplyWorn's.
    std::vector<GameId> items;
    for (const std::vector<Inventory::Entry>* cpStacks : {&cHeld.Entries, static_cast<const std::vector<Inventory::Entry>*>(&part.Items.Entries)})
        for (const auto& cStack : *cpStacks)
            if (std::ranges::find(items, cStack.BaseId) == items.end())
                items.push_back(cStack.BaseId);
    const auto cOf = [cPlayer](const std::vector<Inventory::Entry>& acStacks, const GameId& acItem, bool aParty = false) {
        std::pair<int32_t, std::vector<Inventory::Entry>> of;
        for (Inventory::Entry stack : acStacks)
        {
            if (stack.BaseId != acItem || (cPlayer && PartyItems::IsParty(stack) != aParty))
                continue;
            of.first += stack.Count;
            stack.ExtraWorn = stack.ExtraWornLeft = stack.IsQuestItem = false;
            if (!stack.ContainsExtraData())
                continue;
            const auto it = std::ranges::find_if(of.second, [&](const auto& acSame) { return ItemsParts::SameStack(acSame, stack); });
            if (it != of.second.end())
                it->Count += stack.Count;
            else
                of.second.push_back(stack);
        }
        return of;
    };
    const auto cSameStacks = [](std::vector<Inventory::Entry> aHave, const std::vector<Inventory::Entry>& acWanted) {
        for (const auto& cWanted : acWanted)
        {
            const auto it = std::ranges::find_if(aHave, [&](const auto& acHave) { return acHave.Count == cWanted.Count && ItemsParts::SameStack(acHave, cWanted); });
            if (it == aHave.end())
                return false;
            aHave.erase(it);
        }
        return aHave.empty();
    };
    for (const GameId& cItem : items)
    {
        const auto [cWantedCount, cWantedStacks] = cOf(part.Items.Entries, cItem);
        const auto [cHeldCount, cHeldStacks] = cOf(cHeld.Entries, cItem);
        if (cWantedCount == cHeldCount && cSameStacks(cHeldStacks, cWantedStacks))
            continue;
        spdlog::debug("Copy {:X}: item {:X} {} -> {}", cFormId, cItem.LogFormat(), cHeldCount, cWantedCount);
        auto [count, stacks] = cOf(part.Items.Entries, cItem);
        if (cPlayer)
        {
            const auto [cPartyCount, cPartyStacks] = cOf(cHeld.Entries, cItem, true);
            count += cPartyCount;
            stacks.insert(stacks.end(), cPartyStacks.begin(), cPartyStacks.end());
        }
        m_formBridge.SetCopyItemCount(*cCopy, cItem, count, stacks);
        if (cPlayer && m_hearsCopyItems && cItem != Payloads::PartyGold::kGold)
            m_hearsCopyItems(*cCopy, cItem, cWantedCount - cHeldCount);
    }
    if (ApplyWorn(*cCopy, part.Items))
        m_unsettled.erase(aId);
    else
        m_unsettled.try_emplace(aId, 0.0, 0.0);
}

void InventoryService::OnNotifyPartyGold(const NotifyPartyGold& acMessage) noexcept
{
    const uint32_t cPlayer = m_world.ctx().at<IPlayerBridge&>().GetPlayerFormId();
    AddGold(cPlayer, acMessage.Added);
    Touch(cPlayer); // silent above: its items part takes the gold to its copies
}

// The host decided an item this game's player found is the party's: that many of its stack get the tag where they are,
// never taken back; a plain one is replaced at once, silently, a quest object's never (it would lose its alias).
void InventoryService::RenameAsParty(uint32_t aHolder, const Inventory::Entry& acFound, const std::string& acTagged) const noexcept
{
    const int32_t cRest = acFound.Count - m_formBridge.TagStackInPlace(aHolder, ToGame(acFound.BaseId), acTagged, acFound.Count);
    if (cRest <= 0 || acFound.IsQuestItem)
        return;
    const ScopedInventoryOverride _;
    Inventory::Entry plain = acFound;
    plain.ExtraWorn = plain.ExtraWornLeft = plain.IsQuestItem = false;
    plain.Count = -cRest;
    m_formBridge.ObjectAddOrRemoveItem(aHolder, plain);
    Inventory::Entry tagged = plain;
    tagged.Count = cRest;
    tagged.ExtraName = acTagged;
    m_formBridge.ObjectAddOrRemoveItem(aHolder, tagged);
}

void InventoryService::OnNotifyPartyItem(const NotifyPartyItem& acMessage) noexcept
{
    if (acMessage.Converted > 0)
    {
        Inventory::Entry found = acMessage.Item;
        found.Count = acMessage.Converted;
        found.ExtraName = PartyItems::Untagged(acMessage.Item.ExtraName, m_formBridge.GetFormName(ToGame(acMessage.Item.BaseId)));
        RenameAsParty(0x14, found, acMessage.Item.ExtraName);
    }
    if (m_partyItems)
    {
        std::erase_if(*m_partyItems, [&](const Inventory::Entry& acItem) { return PartyItems::SameStack(acMessage.Item, acItem); });
        if (acMessage.Item.Count > 0)
            m_partyItems->push_back(acMessage.Item);
    }
    SetPartyItem(0x14, acMessage.Item);
    for (const auto cEntity : m_world.view<FormIdComponent>())
        if (const uint32_t cFormId = m_world.get<FormIdComponent>(cEntity).Id; m_actorBridge.IsOtherPlayer(cFormId))
            SetPartyItem(cFormId, acMessage.Item);
    // The story dressed the player: this game's own player puts its copy on; its copies follow its equipment.
    if (acMessage.Wear && acMessage.Item.Count > 0)
        WearPartyItem(acMessage.Item);
    if (acMessage.Shown)
        m_world.ctx().at<IPlayerBridge&>().ShowItemChangeMessage(ToGame(acMessage.Item.BaseId), acMessage.Shown);
}

void InventoryService::OnNotifyItemGift(const NotifyItemGift& acMessage) noexcept
{
    const uint32_t cPlayer = m_world.ctx().at<IPlayerBridge&>().GetPlayerFormId();
    Inventory::Entry gift = acMessage.Item;
    gift.ExtraWorn = gift.ExtraWornLeft = gift.IsQuestItem = false;
    if (acMessage.TopUp)
    {
        const auto cEntries = m_actorBridge.GetActorInventory(cPlayer).Entries;
        if (std::ranges::any_of(cEntries, [&](const Inventory::Entry& acEntry) { return acEntry.BaseId == gift.BaseId && acEntry.Count > 0; }))
            return;
        gift.Count = 1;
    }
    {
        const ScopedInventoryOverride _;
        m_formBridge.ObjectAddOrRemoveItem(cPlayer, gift);
    }
    if (acMessage.Wear)
    {
        if (const auto cOwn = m_actorBridge.Own(cPlayer))
            m_formBridge.ActorWearStack(*cOwn, gift);
        else
            spdlog::debug("{}: no player {:X} to wear the gift", __FUNCTION__, cPlayer);
    }
    Touch(cPlayer); // silent above: its items part reaches its copies
    m_world.ctx().at<IPlayerBridge&>().ShowItemChangeMessage(ToGame(gift.BaseId), gift.Count);
    spdlog::info("InventoryService: the party's gift {:X} x{}{}", gift.BaseId.LogFormat(), gift.Count, acMessage.Wear ? ", worn" : "");
}

void InventoryService::WearPartyItem(const Inventory::Entry& acItem) noexcept
{
    const auto cCarried = m_actorBridge.GetActorInventory(0x14);
    if (std::ranges::any_of(cCarried.Entries, [&](const Inventory::Entry& acEntry) { return acEntry.IsWorn() && PartyItems::SameStack(acItem, acEntry); }))
        return;
    if (const auto cOwn = m_actorBridge.Own(0x14))
        m_formBridge.ActorWearStack(*cOwn, acItem);
    else
        spdlog::debug("{}: no player to wear it", __FUNCTION__);
}

// That stack (its base and name) set to the party's count, silently.
void InventoryService::SetPartyItem(uint32_t aActorFormId, const Inventory::Entry& acItem) const noexcept
{
    if (!m_actorBridge.ActorExists(aActorFormId))
        return;
    Inventory::Entry change = acItem;
    change.Count = acItem.Count - PartyItemCount(aActorFormId, acItem);
    AddPartyItem(aActorFormId, change);
}

void InventoryService::OnNotifyPartyItems(const NotifyPartyItems& acMessage) noexcept
{
    m_partyItems = acMessage.Items;
    // A quest object this game's player held before the party formed (a save) gets its tag too.
    for (const auto& cEntry : m_actorBridge.GetActorInventory(0x14).Entries)
        if (cEntry.IsQuestItem && cEntry.ExtraName.empty() && cEntry.Count > 0)
            RenameAsParty(0x14, cEntry, PartyItems::Tagged("", m_formBridge.GetFormName(ToGame(cEntry.BaseId))));
    SetPartyItems(0x14, acMessage.Items);
    for (const auto cEntity : m_world.view<FormIdComponent>())
        if (const uint32_t cFormId = m_world.get<FormIdComponent>(cEntity).Id; m_actorBridge.IsOtherPlayer(cFormId))
            SetPartyItems(cFormId, acMessage.Items);
}

void InventoryService::SetPartyItems(uint32_t aActorFormId, const std::vector<Inventory::Entry>& acItems) const noexcept
{
    if (!m_actorBridge.ActorExists(aActorFormId))
        return;
    const auto cListed = [&](const Inventory::Entry& acStack) {
        return std::ranges::any_of(acItems, [&](const Inventory::Entry& acItem) { return PartyItems::SameStack(acItem, acStack); });
    };
    for (Inventory::Entry stale : PartyItemsOf(aActorFormId))
        if (!stale.IsQuestItem && !cListed(stale))
        {
            stale.Count = -stale.Count;
            AddPartyItem(aActorFormId, stale);
        }
    for (const Inventory::Entry& cItem : acItems)
        SetPartyItem(aActorFormId, cItem);
}

std::vector<Inventory::Entry> InventoryService::PartyItemsOf(uint32_t aActorFormId) const noexcept
{
    std::vector<Inventory::Entry> stacks;
    for (const auto& cEntry : m_actorBridge.GetActorInventory(aActorFormId).Entries)
    {
        if (!PartyItems::IsParty(cEntry) || cEntry.Count <= 0)
            continue;
        Inventory::Entry stack = cEntry;
        if (stack.IsQuestItem && stack.ExtraName.empty()) // its copies elsewhere are named with the tag
            stack.ExtraName = PartyItems::Tagged("", m_formBridge.GetFormName(ToGame(stack.BaseId)));
        const auto cSame = std::ranges::find_if(stacks, [&](const Inventory::Entry& acParty) { return PartyItems::SameStack(acParty, cEntry); });
        if (cSame != stacks.end())
            cSame->Count += cEntry.Count;
        else
            stacks.push_back(stack);
    }
    return stacks;
}

int32_t InventoryService::PartyItemCount(uint32_t aActorFormId, const Inventory::Entry& acItem) const noexcept
{
    int32_t carried = 0;
    for (const auto& cEntry : m_actorBridge.GetActorInventory(aActorFormId).Entries)
        if (PartyItems::SameStack(acItem, cEntry))
            carried += cEntry.Count;
    return carried;
}

void InventoryService::AddPartyItem(uint32_t aActorFormId, const Inventory::Entry& acItem) const noexcept
{
    if (acItem.Count == 0)
        return;
    Inventory::Entry change = acItem;
    const int32_t cCarried = PartyItemCount(aActorFormId, acItem);
    change.Count = std::max(acItem.Count, -cCarried); // a removal takes at most all
    change.IsQuestItem = false; // a copy: only the holder's stack is the engine's quest item
    {
        const ScopedInventoryOverride _;
        m_formBridge.ObjectAddOrRemoveItem(aActorFormId, change);
    }
    const int32_t cNow = PartyItemCount(aActorFormId, acItem);
    spdlog::info("Party item {:X} '{}' on {:X}: carried {}, asked {}, changed {}, now {}", acItem.BaseId.LogFormat(), acItem.ExtraName,
                 aActorFormId, cCarried, acItem.Count, change.Count, cNow);
    if (cNow != cCarried + change.Count)
    {
        // The engine matched no stack: what was asked, and what is carried (extra data and all).
        const auto cDescribe = [](const Inventory::Entry& acEntry) {
            return std::format("x{} health {} charge {} ench {:X}/{} poison {:X} soul {} worn {}/{} quest {} name '{}'", acEntry.Count,
                               acEntry.ExtraHealth, acEntry.ExtraCharge, acEntry.ExtraEnchantId.LogFormat(), acEntry.ExtraEnchantCharge,
                               acEntry.ExtraPoisonId.LogFormat(), acEntry.ExtraSoulLevel, acEntry.ExtraWorn, acEntry.ExtraWornLeft,
                               acEntry.IsQuestItem, acEntry.ExtraName);
        };
        spdlog::warn("Party item {:X} on {:X} did not change: asked {}", acItem.BaseId.LogFormat(), aActorFormId, cDescribe(change));
        for (const auto& cEntry : m_actorBridge.GetActorInventory(aActorFormId).Entries)
            if (cEntry.BaseId == acItem.BaseId)
                spdlog::warn("  carried {}", cDescribe(cEntry));
    }
}

uint8_t InventoryService::ItemFormType(const GameId& acItem) const noexcept
{
    return m_formBridge.GetFormType(ToGame(acItem));
}

std::string InventoryService::ItemName(const GameId& acItem) const noexcept
{
    return m_formBridge.GetFormName(ToGame(acItem));
}

uint32_t InventoryService::GoldOf(uint32_t aActorFormId) const noexcept
{
    int64_t gold = 0;
    for (const auto& cEntry : m_actorBridge.GetActorInventory(aActorFormId).Entries)
        if (cEntry.BaseId == Payloads::PartyGold::kGold)
            gold += cEntry.Count;
    return static_cast<uint32_t>(std::max<int64_t>(gold, 0));
}

// The owner wears it, so it has it: an item its engine gave back with no container event (an outfit put on again
// after removeallitems) is added to the copy first. EquipManager::Equip does nothing for an item not carried.
void InventoryService::CarryForEquip(const CopyActor& acCopy, const GameId& acItem) const noexcept
{
    const uint32_t cActorFormId = acCopy.FormId();
    for (const auto& cEntry : m_actorBridge.GetActorInventory(cActorFormId).Entries)
        if (cEntry.BaseId == acItem && cEntry.Count > 0)
            return;
    Inventory::Entry carried;
    carried.BaseId = acItem;
    carried.Count = 1;
    const ScopedInventoryOverride _;
    m_formBridge.ObjectAddOrRemoveItem(cActorFormId, carried);
}

void InventoryService::SetGold(uint32_t aActorFormId, uint32_t aGold) const noexcept
{
    if (!m_actorBridge.ActorExists(aActorFormId))
        return;
    Inventory::Entry change;
    change.BaseId = Payloads::PartyGold::kGold;
    change.Count = static_cast<int32_t>(static_cast<int64_t>(aGold) - GoldOf(aActorFormId));
    if (change.Count == 0)
        return;
    const ScopedInventoryOverride _;
    m_formBridge.ObjectAddOrRemoveItem(aActorFormId, change);
}

void InventoryService::OnSpawnItemsApplied(entt::registry& aRegistry, entt::entity aEntity) noexcept
{
    if (!aRegistry.all_of<FormIdComponent>(aEntity))
        return;
    const uint32_t cFormId = aRegistry.get<FormIdComponent>(aEntity).Id;
    if (!m_actorBridge.IsOtherPlayer(cFormId))
        return;
    if (m_partyItems)
        SetPartyItems(cFormId, *m_partyItems);
}

void InventoryService::RunNakedNPCBugChecks() noexcept
{
    if (!m_transport.IsConnected())
        return;

    constexpr auto cDelayBetweenUpdates = 1000ms;

    const auto now = GameClock::Now();
    if (now - m_lastNakedCheck < cDelayBetweenUpdates)
        return;

    m_lastNakedCheck = now;

    const auto view = m_world.view<FormIdComponent>();

    for (const auto entity : view)
    {
        const auto& formIdComponent = view.get<FormIdComponent>(entity);
        const uint32_t formId = formIdComponent.Id;

        // A copy wears its owner's (its items part); ResetInventory does nothing to one (HookResetInventory).
        const auto cOwn = m_actorBridge.Own(formId);
        if (!cOwn || m_actorBridge.IsOtherPlayer(formId))
            continue;

        if (m_actorBridge.IsActorDead(formId))
            continue;

        if (m_formBridge.ActorIsWearingBodyPiece(formId))
            continue;

        if (!m_formBridge.ActorShouldWearBodyPiece(formId))
            continue;

        spdlog::info("InventoryService: {:X} wears no body piece it should: its inventory reset", formId);
        // Don't broadcast changes, it'll just make things messier.
        const ScopedEquipOverride seo;
        const ScopedInventoryOverride sio;

        m_formBridge.ActorResetInventory(*cOwn, false);
        Touch(formId); // silent above: its items part goes out
    }
}

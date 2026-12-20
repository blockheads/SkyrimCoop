#pragma once
#include <algorithm>
#include <fake/FakeInventory.h>
#include <functional>
#include <holders/HolderPort.h>
#include <ItemMenuRebuild.h>
#include <set>
#include <inventory/StackTypes.h>

namespace Coop::Tests
{
// A hovered entry borrows its owner's list until the next UI pass. A rebuild hides the old selection first.
struct FakeHolders final : HolderPort
{
    explicit FakeHolders(FakeInventory& aInventory) : m_inventory(aInventory)
    {
    }
    std::map<uint32_t, HolderRead> objects;
    // 16059 keeps a chest's leveled list and its entry even at zero.
    std::map<uint32_t, Bag> rolls;
    bool reading{}, refuse{}, pending{}, refuseBinding{};
    uint32_t untouched{};
    int reads{}, writes{}, generation{}, listed{};
    int32_t chunk{INT32_MAX};
    std::function<void()> beforeWrite, duringWrite;

    std::vector<ProviderWork> exhausted;
    void Exhausted(ProviderWork aWork, SubjectId) override
    {
        exhausted.push_back(aWork);
    }
    std::vector<std::pair<HolderTarget, LootMismatch>> mismatches;
    void UnmatchedLoot(const HolderTarget& aTarget, const LootMismatch& aMismatch) override
    {
        mismatches.emplace_back(aTarget, aMismatch);
    }
    std::vector<float> speech;
    std::function<void()> restock;
    void EarnSpeech(float aExperience) override
    {
        speech.push_back(aExperience);
    }
    std::optional<HolderRead> OpenShop(const HolderTarget& aMerchant) override
    {
        if (reading)
            return {};
        if (restock)
            restock();
        return Read(aMerchant);
    }
    std::set<SubjectId> goods; // loose items the merchant's faction owns where it sells
    bool Sells(const HolderTarget&, SubjectId aGoods) override { return goods.contains(aGoods); }
    std::vector<HolderAction> transfers;
    std::vector<std::string> notices;
    bool gift{}, refuseGift{}, delayGift{}, postedGift{}, delayHide{};
    std::vector<GiftOffer> offers;
    std::vector<HolderTarget> providers;
    std::map<uint32_t, std::set<ItemId>> filters;
    std::map<StackKey, int32_t> values;
    bool OpenGift(const HolderTarget& aProvider, const GiftOffer& aOffer) override
    {
        if (refuseGift || gift)
            return false;
        offers.push_back(aOffer);
        providers.push_back(aProvider);
        postedGift = delayGift;
        gift = !delayGift;
        return true;
    }
    bool GiftOpen() override { return gift; }
    void CloseGift() override
    {
        if (!delayHide)
            postedGift = gift = false;
    }
    std::string ItemName(ItemId aItem) override
    {
        return m_inventory.DescribeItem(aItem, ItemNames::All).name;
    }
    void Notify(std::string_view aMessage) override
    {
        notices.emplace_back(aMessage);
    }
    // An open ContainerMenu's shown rows. Each write to its target queues a form-named kInventoryUpdate (52849), and the
    // UI pass queues our whole one behind them (51031; guest pickpocket probe 2026-12-19). 51144 refills whole only from
    // a named count of 0; otherwise it re-reads the named forms alone, and the shown rows stayed stale.
    struct ShownList
    {
        uint32_t target{};
        Bag rows;
        int queuedNamed{};
    } menuList;
    PendingRebuilds rebuilds;
    static constexpr uint32_t kPlayerHandle = 0x100000;
    void ShowMenu(uint32_t aForm)
    {
        rebuilds.Drop(0);
        menuList = {aForm, Inspect(aForm).items};
    }
    void HideMenu()
    {
        rebuilds.Drop(0);
        menuList = {};
    }
    // The UI's message pass for that menu: our watch zeroes the count and queues its whole update (RebuildNoted), then the
    // menu answers the queued updates in order.
    void UiPass()
    {
        if (!menuList.target || !menuList.queuedNamed)
            return;
        const uint32_t target = objects.at(menuList.target).handle;
        rebuilds.Queue(0, &menuList);
        int named = 0;
        for (; menuList.queuedNamed; --menuList.queuedNamed)
            if (!rebuilds.Arrive(0, &menuList, {.Inventory = true, .Handle = target, .Named = true}, kPlayerHandle, target))
                ++named;
        if (rebuilds.Arrive(0, &menuList, {.Inventory = true, .Handle = kPlayerHandle}, kPlayerHandle, target))
            named = 0;
        if (!named)
            menuList.rows = Inspect(menuList.target).items;
    }
    bool Hover()
    {
        if (pending)
        {
            listed = generation;
            pending = false;
        }
        return listed == generation;
    }
    std::optional<HolderRead> PrepareHolder(const HolderTarget& aTarget) override
    {
        if (gift && aTarget.id.life != LifeId{})
            return {};
        if (!reading && aTarget.form == untouched && objects.contains(untouched) &&
            (!aTarget.handle || objects.at(untouched).handle == aTarget.handle))
            untouched = 0;
        return Read(aTarget);
    }
    std::optional<HolderRead> Read(const HolderTarget& aTarget) override
    {
        ++reads;
        if (reading)
            return {};
        const auto row = objects.find(aTarget.form);
        if (aTarget.form == untouched || row == objects.end() ||
            (aTarget.handle && aTarget.handle != row->second.handle))
            return HolderRead{};
        return Inspect(aTarget.form);
    }
    std::optional<HolderRead> Change(const HolderTarget& aTarget, const HolderEdit& aEdit) override
    {
        if (beforeWrite)
            beforeWrite();
        if ((gift && (aTarget.id.life != LifeId{} || aEdit.player)) || (aEdit.player && m_inventory.reader))
            return {};
        auto before = Read(aTarget);
        if (!before || !before->handle || refuse)
            return before;
        if (aEdit.giftFilter && *aEdit.giftFilter && !filters[*aEdit.giftFilter].contains(aEdit.item.base))
            return before;
        auto& row = objects.at(aTarget.form);
        if (aEdit.item.HasBinding())
        {
            const auto id = aEdit.item.alias;
            const auto stack = m_inventory.bound.find(id);
            if (!aEdit.player || refuseBinding || stack == m_inventory.bound.end() || stack->second != aEdit.item)
                return before;
            std::vector<Quantity> carriedLists;
            for (const auto& [item, count] : m_inventory.bag)
                if (item.HasBinding() && count > 0)
                    carriedLists.push_back({item, count});
            if (!aEdit.recheck || !aEdit.recheck({*aEdit.player, {aEdit.item, std::abs(aEdit.delta)}},
                                                 before->bindings, carriedLists))
                return before;
            if (aEdit.delta == 1)
            {
                const auto carried = m_inventory.bag.find(aEdit.item);
                if (carried == m_inventory.bag.end() || carried->second != 1 ||
                    std::ranges::find(before->bindings, Quantity{aEdit.item, 1}) != before->bindings.end())
                    return before;
                m_inventory.bag.erase(carried);
                m_inventory.holders[id] = SubjectId{aTarget.form};
            }
            else if (aEdit.delta == -1 && m_inventory.holders[id] == SubjectId{aTarget.form})
            {
                if (aEdit.player == HolderActions::Steal && stack->second.owner == ItemId{})
                    stack->second.owner = row.owner;
                ++m_inventory.bag[stack->second];
                m_inventory.holders[id] = SubjectId{0x14};
            }
            else
                return before;
            ++m_inventory.aliasEvents;
            ++generation;
            pending = true;
            if (duringWrite)
                duringWrite();
            auto after = Inspect(aTarget.form);
            after.attempted = 1;
            if (aEdit.giftFilter)
                after.giftUnit = values[aEdit.item];
            for (const auto& [item, count] : m_inventory.bag)
                if (item.HasBinding() && count)
                    after.playerBindings.push_back({item, count});
            return after;
        }
        const auto it = before->items.find(aEdit.item);
        const auto count = it == before->items.end() ? 0 : it->second;
        if (count != aEdit.before)
            return before;
        auto delta = std::clamp(aEdit.delta, -chunk, chunk);
        auto& lists = rolls[aTarget.form];
        const auto roll = lists.find(aEdit.item);
        const bool rolled = delta < 0 && roll != lists.end() && roll->second > 0;
        if (rolled)
            delta = std::max(delta, -roll->second);
        if (aEdit.player)
        {
            // 16059 with a target sends 16149 with both references and moves the native list.
            auto item = aEdit.item;
            item.worn = item.wornLeft = false;
            if (aEdit.player == HolderActions::Steal && item.owner == ItemId{} && item.base != kGold)
                item.owner = row.owner;
            auto& held = m_inventory.bag[item];
            delta = std::min(delta, held);
            if (!delta)
                return before;
            held -= delta;
            if (!held)
                m_inventory.bag.erase(item);
            transfers.push_back(*aEdit.player);
        }
        if (rolled)
            roll->second += delta;
        else
        {
            auto& held = row.items[aEdit.item];
            held += delta;
            if (!held)
                row.items.erase(aEdit.item);
        }
        ++writes;
        ++generation;
        pending = true;
        if (aTarget.form == menuList.target)
            ++menuList.queuedNamed;
        if (duringWrite)
            duringWrite();
        auto after = Inspect(aTarget.form);
        after.attempted = delta < 0 ? -delta : delta;
        if (aEdit.giftFilter)
            after.giftUnit = values[aEdit.item];
        return after;
    }

  private:
    FakeInventory& m_inventory;

    [[nodiscard]] HolderRead Inspect(uint32_t aForm) const
    {
        auto result = objects.at(aForm);
        // The alias mover and menu inspect the same physical list.
        for (const auto& [id, source] : m_inventory.holders)
            if (source == SubjectId{aForm})
                if (const auto key = m_inventory.bound.find(id); key != m_inventory.bound.end())
                    result.bindings.push_back({key->second, 1});
        if (const auto row = rolls.find(aForm); row != rolls.end())
            for (const auto& [item, count] : row->second)
            {
                const auto total = StackCounts{0, count, true}.Total();
                // Exercise a retained list reporting one even after its entry reaches zero.
                if (const auto n = CountList(total, std::max(1, count), &item).count)
                    result.items[item] += n;
            }
        return result;
    }
};
} // namespace Coop::Tests

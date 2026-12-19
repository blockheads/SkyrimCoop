#pragma once
#include <adapters/Inventory/PlacedOwnership.h>
#include <fake/FakePlacedItem.h>
#include <crime/CrimePort.h>
#include <fake/ConversationGames.h>
#include <fake/FakeCombat.h>
#include <fake/FakeHolders.h>
#include <fake/FakeWorld.h>
#include <fake/FixtureGame.h>
#include <fake/TravelGames.h>
#include <functional>

namespace Coop::Tests
{
constexpr uint32_t holdFaction = 0xfe112345;
constexpr HolderMenu strongbox{0x1a001, 71};
constexpr HolderTarget evidenceChest{{SubjectId{0x1a002}}, 0x1a002, 72};
inline const ItemId shopOwner{0x1340};
inline StackKey Stolen(ItemId aOwner = shopOwner)
{
    StackKey item{ItemId{0x12eb7}};
    item.owner = aOwner;
    return item;
}

struct FakeJustice final : CrimePort
{
    PartyCrime state;
    std::shared_ptr<CrimeCallbacks> input;
    std::vector<BountyLine> lines;
    std::vector<int32_t> costs;
    std::vector<std::pair<ActorLife, ActorLife>> pockets;
    std::vector<Theft> thefts;
    struct Loose
    {
        TheftTarget item;
        uint32_t keeper{}, keeperCell{};
    };
    std::map<SubjectId, Loose> drops;
    // The placed items' owners, shared with this game's FakeInventory (CrimeGame binds it).
    const std::map<SubjectId, FakePlacedItem>* placed{};
    uint32_t cell{};
    std::vector<TheftTarget> targets;
    std::vector<uint32_t> caught;
    std::vector<std::pair<ActorLife, uint32_t>> checks;
    uint32_t catchOn{};
    std::map<SubjectId, int32_t> detection;
    static constexpr uintptr_t keeperProcess = 30;
    static constexpr uint32_t keeperHandle = 87;
    uintptr_t pending{};

    bool host{};
    std::map<SubjectId, ActorLife> players;
    void Publish(std::shared_ptr<CrimeCallbacks> aInput, const CopyView& aView) override
    {
        input = std::move(aInput);
        host = aView.here == aView.host;
        players.clear();
        for (const auto& [id, actor] : aView.actors)
            if (actor.record.player)
                players[id] = actor.record.actor.body;
    }
    void Clear(const CrimeCallbacks& aInput) override
    {
        if (input.get() == &aInput)
            input.reset();
    }
    std::map<SubjectId, unsigned> sightings;
    std::set<SubjectId> reset;
    void Maintain(ActorLife aCopy, bool aChanged, bool aDetect) override
    {
        if (aDetect)
            ++sightings[aCopy.actor];
        if (aChanged)
            reset.insert(aCopy.actor);
    }
    mutable int reads{};
    void Write(PartyCrime aState)
    {
        state = std::move(aState);
        if (input)
            input->Changed();
    }
    PartyCrime Read() const override
    {
        ++reads;
        return state;
    }
    void Apply(const PartyCrime&, const PartyCrime& aState) override
    {
        state = aState;
    }
    void Show(BountyLine aLine) override
    {
        lines.push_back(aLine);
    }
    void Caught(uint32_t aOpening) override
    {
        caught.push_back(aOpening);
    }
    bool skillsReady{true};
    std::function<void()> onLoss;
    bool LoseProgress(int32_t aBounty) override
    {
        if (!skillsReady)
            return false;
        costs.push_back(aBounty);
        if (onLoss)
            onLoss();
        return true;
    }
    void Serve(int32_t aBounty, uint32_t aLosses = 1)
    {
        REQUIRE(LoseProgress(aBounty));
        input->Served({aBounty, aLosses});
    }
    void Report(uint32_t aPrice, bool aViolent = false)
    {
        const BountyLine line{holdFaction, aPrice};
        Show(line);
        input->Report(line);
        if (state.holds.empty())
            state.holds.push_back({holdFaction});
        auto& hold = state.holds.front();
        (aViolent ? hold.violent : hold.nonViolent) += aPrice;
        input->Changed();
    }
    std::vector<Quantity> failed;
    void FailedDeposit(const HolderTarget&, const Quantity& aDue) override
    {
        failed.push_back(aDue);
    }
    void Steal(const Theft& aDeed) override
    {
        if (placed && !aDeed.container)
            if (const auto found = placed->find(aDeed.object); found != placed->end())
            {
                const auto* owner = Native::TheftOwner(found->second);
                if (!owner)
                    return;
                targets.push_back({static_cast<uint32_t>(aDeed.object), *owner});
            }
        if (const auto found = drops.find(aDeed.object); found != drops.end())
        {
            const auto& drop = found->second;
            const auto target = CrimeCallbacks::TheftAlarm(drop.item, true, drop.keeperCell == cell, drop.keeper);
            if (!target)
                return;
            targets.push_back(*target);
        }
        thefts.push_back(aDeed);
        Assign(aDeed.player, thefts.size());
    }
    void Assault(const Strike& aHit)
    {
        const auto route =
            CrimeCallbacks::Violence(host, players.contains(aHit.attacker.actor), players.contains(aHit.victim.actor));
        if (route == Accusation::Party)
            Assign(aHit.attacker, aHit.sequence);
    }
    void Assign(ActorLife aPlayer, uintptr_t aCrime)
    {
        pending = aCrime;
        const auto sight = detection.find(aPlayer.actor);
        input->Assign(keeperProcess, pending, keeperHandle, true, sight == detection.end() ? -1000 : sight->second,
                      aPlayer);
    }
    void Respond(bool aAssault = false)
    {
        const auto finding = input->Pending(keeperProcess, pending, keeperHandle);
        const auto doer = players.find(finding.awaiting.actor);
        if (doer != players.end() && doer->second == finding.awaiting && !detection.contains(doer->first))
            return;
        if (finding.decision == WitnessDecision::Seen)
            Report(aAssault ? 40 : 19, aAssault);
        input->Resolved(keeperProcess, std::exchange(pending, 0));
    }
    void Pickpocket(ActorLife aPlayer, ActorLife aVictim) override
    {
        pockets.emplace_back(aPlayer, aVictim);
    }
    bool TryLock(ActorLife aPlayer, uint32_t aLock) override
    {
        checks.emplace_back(aPlayer, aLock);
        return checks.size() >= catchOn;
    }
};

struct CrimeGame
{
    PlayerId id;
    ActorLife body;
    FakeInventory items;
    FakeCopies actors;
    FakePlayback playback{actors};
    FakeTravel travel{playback};
    FakeConversation menu;
    FakeHolders holders{items};
    FakeWorld objects;
    FakeJustice law;
    FakeCombat combat;
    FixtureGame game;
    CrimeGame(PlayerId aId, ActorLife aLife)
        : id(aId), body(aLife), game(world, id, ana, body,
                                     {.inventory = items,
                                      .copies = &actors,
                                      .movement = &playback,
                                      .holders = &holders,
                                      .combat = &combat,
                                      .travel = &travel,
                                      .companions = &travel,
                                      .dialogue = &menu,
                                      .objects = &objects,
                                      .crime = &law})
    {
        travel.Stand(inn);
        law.placed = &items.placed;
        holders.objects[strongbox.form] = {strongbox.handle, shopOwner};
        holders.objects[evidenceChest.form].handle = evidenceChest.handle;
        auto& cell = objects.Put(0x165b3, ObjectKind::Cell);
        cell.base = 0;
        cell.model = false;
    }
    void Join(FixtureGame& aHost, const Bag& aBag)
    {
        // Quest lists arrive in the native image. Adjust cannot create them during ordinary bag replay.
        for (const auto& [item, count] : aBag)
            if (item.HasBinding())
                items.bag[item] = count;
        REQUIRE(aHost.Join(id, {body}, aBag));
    }
    void Step(uint64_t aNow)
    {
        actors.Render();
        travel.Process(*game.Trips().Gate());
        game.UpdateAt(aNow);
        game.BetweenFrames();
    }
    void Pick(uint32_t aRow = 0)
    {
        auto& dialogue = game.Conversations();
        dialogue.Vote(MakeVote(dialogue.Current(), body, DialogueAction::Pick, aRow));
    }
};

struct CrimeGames
{
    CrimeGame home{ana, first}, guest{ben, second}, other{cy, third};
    FixtureGame& host = home.game;
    HostInventory& bags = *host.HostItems();
    uint64_t now{1000};
    std::vector<CrimeGame*> guests{&guest};
    explicit CrimeGames(const Bag& aGuest = {}, const Bag& aHost = {})
    {
        home.Join(host, aHost);
        guest.Join(host, aGuest);
        host.Actors().Report(Dressed(first));
        host.Actors().Report(Dressed(guard));
        guest.game.Actors().Report(Dressed(second));
        Frame();
    }
    void Join(const Bag& aBag = {})
    {
        other.Join(host, aBag);
        guests.push_back(&other);
        other.game.Actors().Report(Dressed(third));
        Frame();
    }
    void Frame(int aCount = 12)
    {
        for (int i = 0; i < aCount; ++i)
        {
            for (auto* game : guests)
                for (auto& packet : game->game.Outgoing())
                    host.Bind(game->id).Receive(std::move(packet.bytes));
            now += 50;
            home.Step(now);
            for (auto& packet : host.Outgoing())
                for (const auto* game : guests)
                    if (packet.destination == game->id)
                        game->game.Bind(ana).Receive(std::move(packet.bytes));
            for (auto* game : guests)
                game->Step(now + 2000);
        }
    }
    void Take(bool aTheft = true)
    {
        const auto item = Stolen();
        bags.Place({cup, item, true});
        for (auto* side : {&home, &guest})
        {
            side->items.objects[cup] = true;
            side->items.stacks[cup] = {item, 1};
        }
        Frame();
        if (aTheft)
            guest.items.forbidden.insert(cup);
        Tap(guest.game);
        Tap(guest.game);
        Frame();
    }
    void Arrest()
    {
        home.game.Conversations().Vote({DialogueAction::Force, first, guard, {}, 0, 0, 40});
        Frame();
        REQUIRE(home.menu.screen.open);
        REQUIRE(guest.menu.screen.open);
        REQUIRE(home.menu.starts.size() == 1);
    }
};
} // namespace Coop::Tests

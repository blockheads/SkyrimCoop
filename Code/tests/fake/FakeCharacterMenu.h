#pragma once
#include <fake/FakeCreation.h>
#include <functional>
#include <join/CharacterMenuPort.h>
#include <join/CreationRun.h>
#include <join/rules/SaveRequests.h>

namespace Coop::Tests
{
// Drive the real creator. Tests control the native menus, the offer and the captured records independently.
struct FakeCharacterMenu : CharacterMenuPort
{
    FakeCreation native;
    CreationRun creation{native};
    MenuStatus status{.inGame = true};
    std::optional<Catalogue> offer;
    std::vector<Character> profiles;
    PlayerCapture current, created;
    std::vector<Selection> sent;
    std::vector<GuestDeparture> departures;
    std::function<void()> duringBackup;
    bool allowBackup{true}, allowStart{true}, allowChoice{true}, displaced{};
    unsigned loads{}, reads{}, createdReads{}, backups{}, starts{}, cancelled{}, selected{};
    uint64_t account{};

    MenuStatus Status() const override
    {
        return status;
    }
    const std::optional<Catalogue>& Offer() const override
    {
        return offer;
    }
    std::vector<Character> LoadProfiles(uint64_t aAccount) override
    {
        ++loads;
        account = aAccount;
        return profiles;
    }
    PlayerCapture Capture(uint64_t aAccount, CharacterSourceRow aSource) override
    {
        account = aAccount;
        if (aSource == CharacterSourceRow::Created)
        {
            ++createdReads;
            return created;
        }
        ++reads;
        if (status.readingItems)
            return {{}, "Close the inventory menu before bringing this character."};
        return current;
    }
    bool BackUp() override
    {
        ++backups;
        status.hasBackup = allowBackup;
        if (duringBackup)
            duringBackup();
        return allowBackup;
    }
    void ForgetBackup() override
    {
        status.hasBackup = false;
    }
    bool StartCreation() override
    {
        ++starts;
        return allowStart && creation.Start(status.now);
    }
    CreationUpdate PumpCreation() override
    {
        const auto state = creation.Pump(status.now);
        return {state == CreationRun::State::Creating, state == CreationRun::State::Completed, creation.Displaced()};
    }
    void CancelCreation() override
    {
        ++cancelled;
        creation.Cancel();
    }
    void Displaced() override
    {
        displaced = true;
    }
    bool Choose(const Selection& aSelection) override
    {
        if (!allowChoice || !offer || offer->world != aSelection.offered)
            return false;
        sent.push_back(aSelection);
        offer.reset();
        return true;
    }
    void Selected() override
    {
        ++selected;
    }
    void Leave(GuestDeparture aCause) override
    {
        departures.push_back(aCause);
        offer.reset();
    }
};
} // namespace Coop::Tests

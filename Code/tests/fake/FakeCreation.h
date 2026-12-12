#pragma once
#include <functional>
#include <join/CreationPort.h>
#include <memory>
#include <optional>
#include <vector>

namespace Coop::Tests
{
// Requests do not advance Skyrim. Each test supplies the later menu, equipment and script observations.
struct FakeCreation final : CreationPort
{
    enum class Call : uint8_t
    {
        Return,
        Enter,
        Dress,
        Open,
        Watch,
        Spells,
        End
    };

    CreationMenus menus;
    bool available{true};
    bool inRoom{};
    bool dressed{};
    bool named{};
    uint64_t revision{};
    std::shared_ptr<bool> spells;
    std::function<void()> onEnter;
    std::optional<Call> refuse;
    std::vector<Call> calls;
    mutable unsigned roomReads{}, dressReads{}, revisionReads{};

    CreationMenus Menus() const override
    {
        return menus;
    }
    bool Available() const override
    {
        return available;
    }
    bool ReturnToMenu() override
    {
        return Record(Call::Return);
    }
    bool EnterRoom() override
    {
        if (!Record(Call::Enter))
            return false;
        if (onEnter)
            onEnter();
        return true;
    }
    bool InRoom() const override
    {
        ++roomReads;
        return inRoom;
    }
    bool Dress() override
    {
        return Record(Call::Dress);
    }
    bool Dressed() const override
    {
        ++dressReads;
        return dressed;
    }
    bool OpenMenu() override
    {
        return Record(Call::Open);
    }
    bool WatchName() override
    {
        named = false;
        return Record(Call::Watch);
    }
    bool Named() const override
    {
        return named;
    }
    bool AddRaceSpells() override
    {
        if (!Record(Call::Spells))
            return false;
        spells = std::make_shared<bool>(false);
        return true;
    }
    bool SpellsGiven() const override
    {
        return spells && *spells;
    }
    uint64_t ProgressRevision() const override
    {
        ++revisionReads;
        return revision;
    }
    void End() override
    {
        calls.push_back(Call::End);
        named = false;
        spells.reset();
    }

  private:
    bool Record(Call aCall)
    {
        calls.push_back(aCall);
        return refuse != aCall;
    }
};
} // namespace Coop::Tests

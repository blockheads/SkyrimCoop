#pragma once
#include <charconv>
#include <fake/ActorGames.h>
#include <memory>
#include <tools/DeveloperPort.h>
#include <world/WorldInput.h>
#include <world/rules/Console.h>

namespace Coop::Tests
{
struct FakeDeveloper final : DeveloperPort
{
    FakeCopies copies;
    FakeInventory inventory;
    std::shared_ptr<WorldInput> console;
    std::vector<std::string> lines;
    bool god{};
    unsigned toggles{}, kills{};
    std::optional<uint8_t> odds;
    std::optional<ActorKey> at;
    std::optional<HorseOrder> horses;
    uint32_t nextForm{0xff000301};

    // Fixed rolls for the wolf list and a light plugin's unrelated list.
    static uint32_t Pick(uint32_t aBase)
    {
        if (aBase == 0xb83c2)
            return 0x23abe;
        if (aBase == 0xfe001237)
            return 0xfe001238;
        return aBase;
    }

    void Place(uint32_t aBase, uint32_t aCount, std::optional<uint32_t> aOwner = {})
    {
        if (!copies.population)
            copies.population.emplace();
        for (uint32_t i = 0; i < aCount; ++i)
        {
            auto npc = Dressed({});
            npc.looks.base = aBase;
            npc.state.mountOwner = aOwner;
            copies.population->push_back({nextForm, nextForm & 0xffff, std::move(npc)});
            ++nextForm;
        }
    }

    void Console(const std::string& aLine) override
    {
        lines.push_back(aLine);
        constexpr std::string_view prefix = ".placeatme ";
        const auto name = aLine.find(prefix);
        if (name == std::string::npos)
            return;
        // The queued player command goes through the same interpreter as a typed console line.
        if (console && aLine.starts_with("player."))
        {
            const auto edit = ConsoleEdit("PlaceAtMe", aLine, 0x14);
            if (edit && console->Console(*edit, Pick(edit->form) != edit->form))
                return;
        }
        const auto* end = aLine.data() + aLine.size();
        uint32_t base{}, count{};
        const auto form = std::from_chars(aLine.data() + name + prefix.size(), end, base, 16);
        REQUIRE(form.ec == std::errc{});
        REQUIRE(form.ptr != end);
        REQUIRE(*form.ptr == ' ');
        const auto number = std::from_chars(form.ptr + 1, end, count);
        REQUIRE(number.ec == std::errc{});
        REQUIRE(number.ptr == end);
        REQUIRE(count <= 20);
        Place(Pick(base), count);
    }

    [[nodiscard]] bool GodMode() const override
    {
        return god;
    }

    void GodMode(bool aOn) override
    {
        god = aOn;
        ++toggles;
    }

    void KillMoveChance(std::optional<uint8_t> aChance) override
    {
        odds = aChance;
    }

    void KillHostiles() override
    {
        ++kills;
        if (copies.population)
            for (auto& npc : *copies.population)
                if (npc.actor && npc.actor->looks.base == 0x23abe)
                    npc.actor->state.dead = true;
    }

    [[nodiscard]] uint32_t ReferenceId(const ActorKey* apCopy) override
    {
        if (!apCopy)
            return 0x14;
        const auto it = copies.actors.find(apCopy->body.actor);
        return it != copies.actors.end() && it->second.key == *apCopy ? apCopy->form : 0;
    }

    void Horses(const ActorKey* apCopy, const HorseOrder& aOrder) override
    {
        if (!ReferenceId(apCopy))
            return;
        if (apCopy)
            at = *apCopy;
        horses = aOrder;
        Place(aOrder.base, aOrder.count, aOrder.owner);
    }
};
} // namespace Coop::Tests

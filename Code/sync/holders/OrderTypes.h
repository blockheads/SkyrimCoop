#pragma once
#include <Values/ScriptActions.h>
#include <Values/WorldSave.h>
#include <holders/HolderTypes.h>
#include <party/PaymentTypes.h>
#include <variant>

namespace Coop
{
struct ScriptMove
{
    ScriptAction action;
    uint32_t handle{};
    std::vector<Amount> parts;
    std::size_t next{};
    std::optional<uint64_t> waitingSince;
};

struct ScriptDebit
{
    PlayerId picker;
    Operation source;
    ItemId item;
    uint32_t count;
    WatchedItem watch;
    bool world{};
};

struct HolderOrder
{
    PlayerId sender{};
    std::variant<HolderRequest, ScriptMove, ScriptDebit> request;
    bool credited{};

    [[nodiscard]] bool GiftRequest() const
    {
        const auto* menu = std::get_if<HolderRequest>(&request);
        return menu && (menu->gift || (menu->move && menu->move->action.gift));
    }
    [[nodiscard]] SubjectId Target() const
    {
        if (const auto* move = std::get_if<ScriptMove>(&request))
            return move->action.target.actor;
        const auto* menu = std::get_if<HolderRequest>(&request);
        return menu ? menu->holder.object : SubjectId{};
    }
};

struct Storefront
{
    ActorLife customer;
    HolderTarget merchant;
    HolderTarget chest;
    ShopView view;
    bool refresh{};
};
struct TrainerDeposit
{
    uint32_t missing{};
    int32_t submitted{};
};
} // namespace Coop

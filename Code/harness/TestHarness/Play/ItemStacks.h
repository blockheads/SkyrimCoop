#pragma once
#include <Values/Holdings.h>
#include <nlohmann/json.hpp>
#include <optional>
#include <string_view>

struct ExtraDataList;
struct TESBoundObject;
struct TESObjectREFR;

namespace TestHarness::Items
{
using Json = nlohmann::json;

[[nodiscard]] inline Json Failure(const char* apReason)
{
    return {{"ok", false}, {"error", apReason}};
}

[[nodiscard]] Json Inspect(std::string_view aCommand, const Json& aRequest);
[[nodiscard]] Json Recipe(uint32_t aForm);

// Borrow the actual list only up to the next native operation.
struct Selection
{
    Coop::Quantity stack;
    ExtraDataList* list{};
};
[[nodiscard]] std::optional<Selection> Select(const TESObjectREFR& aPlayer, TESBoundObject& aBase, int32_t aCount,
                                              bool aPlain);
[[nodiscard]] int32_t Count(const TESObjectREFR& aHolder, TESBoundObject& aBase, const Coop::StackKey& aKey);
} // namespace TestHarness::Items

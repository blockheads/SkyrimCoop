#pragma once
#include <Values/Identity.h>
#include <optional>
#include <span>

namespace Coop
{
struct Holding
{
    PlayerId player{};
    int32_t count{};
    bool operator==(const Holding&) const = default;
};

enum class Cost : uint8_t
{
    Gold,
    Goods
};
enum class Operation : uint8_t
{
    WorldScript,
    Fine,
    Personal,
    Menu
};
enum class Source : uint8_t
{
    Specific,
    Party,
    Personal
};
struct ItemFilter
{
    SubjectId quest{};
    SubjectId alias{};
    std::span<const ItemId> forms;
};

struct QuantityContext
{
    Operation operation{};
    std::optional<SubjectId> object;
    SubjectId quest{};
    SubjectId playerAlias{};
    bool active{};
    std::span<const ItemFilter> filters;
};
} // namespace Coop

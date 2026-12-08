#pragma once

#include <core/CopyRecords.h>
#include <Wire/Archive.h>

#include <optional>
#include <string>
#include <type_traits>
#include <variant>

// A row, one line: what a copy takes from its owner (docs/design/ownership.md, "What a copy takes").
//     const CopyRow s_perks = Follows<RecordKind::kPerks>(Players, EveryFrame, &ReadPerks, &ApplyPerks);
// ReadPerks takes this game's actor and returns the value; ApplyPerks takes a copy and that value and says Done or
// Later. The compiler checks both against each other; CopyRecords does the rest.

inline constexpr Who Players = Who::Players;
inline constexpr Who Actors = Who::Actors;

struct EveryFrame_t
{
};
inline constexpr EveryFrame_t EveryFrame;
// Read when TEvent names the actor (its ActorId, a form id).
template <class TEvent> struct On_t
{
};
template <class TEvent> inline constexpr On_t<TEvent> On;

// An engine's actor by form id, as the side a row's functions take: none (not here), its own or a copy. Each engine
// defines At for its pair (Copy/Rows.h, the fake's FakeRows.cpp).
template <class TOwned, class TCopy> struct SideAt
{
    static std::optional<std::variant<TOwned, TCopy>> At(uint32_t aFormId) noexcept;
};

// Made at a namespace's scope: the row is in CopyRows() before main.
struct CopyRow
{
    explicit CopyRow(const Row& acRow) { CopyRows().push_back(acRow); }
};

namespace FollowsDetail
{
// A name is its own bytes (the host's player list reads them); any other value its Fields.
template <class T> std::string Encode(const T& acValue) noexcept
{
    if constexpr (std::is_same_v<T, std::string>)
        return acValue;
    else
        return Wire::ToBytes(acValue);
}
template <class T> bool Decode(const std::string& acBytes, T& aValue) noexcept
{
    if constexpr (std::is_same_v<T, std::string>)
    {
        aValue = acBytes;
        return true;
    }
    else
        return Wire::FromBytes(acBytes, aValue);
}

template <class TEvent> void Changed(Row::Changed_t& aChanged, const TEvent& acEvent)
{
    aChanged(acEvent.ActorId);
}
template <class TEvent> entt::scoped_connection Listen(entt::dispatcher& aDispatcher, Row::Changed_t& aChanged)
{
    return entt::scoped_connection{aDispatcher.sink<TEvent>().template connect<&Changed<TEvent>>(aChanged)};
}
constexpr Row::Listen_t ListenOf(EveryFrame_t) noexcept
{
    return nullptr;
}
template <class TEvent> constexpr Row::Listen_t ListenOf(On_t<TEvent>) noexcept
{
    return &Listen<TEvent>;
}
} // namespace FollowsDetail

template <RecordKind Kind, class TWhen, class T, class TOwned, class TCopy>
[[nodiscard]] CopyRow Follows(Who aWho, TWhen aWhen, T (*apRead)(TOwned), Applied (*apApply)(TCopy, const T&))
{
    using Side = SideAt<TOwned, TCopy>;
    Row row{Kind, aWho, FollowsDetail::ListenOf(aWhen), {}, {}};
    row.Read = [apRead](uint32_t aFormId) -> std::optional<std::string> {
        const auto cSide = Side::At(aFormId);
        if (!cSide || !std::holds_alternative<TOwned>(*cSide))
            return std::nullopt;
        return FollowsDetail::Encode(apRead(std::get<TOwned>(*cSide)));
    };
    row.Apply = [apApply](uint32_t aFormId, const std::string& acBytes) {
        const auto cSide = Side::At(aFormId);
        // Its actor not loaded yet: Later. This game's own (a part held from before a take): nothing to do.
        if (!cSide)
            return Applied::Later;
        T value{};
        if (!std::holds_alternative<TCopy>(*cSide) || !FollowsDetail::Decode(acBytes, value))
            return Applied::Done;
        return apApply(std::get<TCopy>(*cSide), value);
    };
    return CopyRow{row};
}

#pragma once

#include <ActorTokens.h>
#include <core/Follows.h>

// A row's actor in Skyrim (core/Follows.h): the form's actor, as its side's token (SideOf).
template <> std::optional<std::variant<OwnedRef, CopyRef>> SideAt<OwnedRef, CopyRef>::At(uint32_t aFormId) noexcept;

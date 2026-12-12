#pragma once
#include <Values/WorldSave.h>
#include <Wire/Message.h>

namespace Payloads
{
struct CharacterUpdate
{
    Coop::CharacterId id{};
    Coop::ActorLife body{};
    Coop::CharacterSheet sheet;

    template <class T> void Fields(T& a) noexcept
    {
        a(id, body, sheet);
    }
    bool operator==(const CharacterUpdate&) const = default;
};
// clang-format off
} // namespace Payloads
struct RequestCharacterSheet final : MessageOf<Payloads::CharacterUpdate, kRequestCharacterSheet> {};
// clang-format on

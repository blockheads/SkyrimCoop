#pragma once

#include <Opcodes.h>
#include <Wire/Archive.h>
#include <Wire/Buffer.h>
#include <Wire/Serialization.h>

#include <memory>
#include <type_traits>

using Wire::Serialization;

// A message's base: its opcode, then its own bytes (SerializeRaw); the factory reads the opcode.
struct RequestMessage
{
    explicit RequestMessage(RequestOpcode aOpcode)
        : m_opcode(aOpcode)
    {
    }

    virtual ~RequestMessage() = default;
    RequestMessage(const RequestMessage&) = default;
    RequestMessage& operator=(const RequestMessage&) = default;
    RequestMessage(RequestMessage&&) noexcept = default;
    RequestMessage& operator=(RequestMessage&&) noexcept = default;

    void Serialize(Wire::Buffer::Writer& aWriter) const noexcept
    {
        aWriter.WriteBits(m_opcode, sizeof(m_opcode) * 8);
        SerializeRaw(aWriter);
    }
    virtual void SerializeRaw(Wire::Buffer::Writer& aWriter) const noexcept = 0;
    virtual void DeserializeRaw(Wire::Buffer::Reader& aReader) noexcept = 0;

    [[nodiscard]] RequestOpcode GetOpcode() const noexcept { return m_opcode; }

private:
    RequestOpcode m_opcode;
};

struct NotifyMessage
{
    explicit NotifyMessage(NotifyOpcode aOpcode)
        : m_opcode(aOpcode)
    {
    }

    virtual ~NotifyMessage() = default;
    NotifyMessage(const NotifyMessage&) = default;
    NotifyMessage& operator=(const NotifyMessage&) = default;
    NotifyMessage(NotifyMessage&&) noexcept = default;
    NotifyMessage& operator=(NotifyMessage&&) noexcept = default;

    void Serialize(Wire::Buffer::Writer& aWriter) const noexcept
    {
        aWriter.WriteBits(m_opcode, sizeof(m_opcode) * 8);
        SerializeRaw(aWriter);
    }
    virtual void SerializeRaw(Wire::Buffer::Writer& aWriter) const noexcept = 0;
    virtual void DeserializeRaw(Wire::Buffer::Reader& aReader) noexcept = 0;

    [[nodiscard]] NotifyOpcode GetOpcode() const noexcept { return m_opcode; }

private:
    NotifyOpcode m_opcode;
};

// A message: a plain struct (its Fields, Wire/Archive.h) under an opcode.
//     struct NotifyDismount final : MessageOf<Payloads::Mount, kNotifyDismount> {};
template <class TStruct, auto cOpcode>
struct MessageOf : std::conditional_t<std::is_same_v<decltype(cOpcode), RequestOpcode>, RequestMessage, NotifyMessage>, TStruct
{
    using MessageBase = std::conditional_t<std::is_same_v<decltype(cOpcode), RequestOpcode>, RequestMessage, NotifyMessage>;
    using Payload = TStruct;
    static constexpr decltype(cOpcode) Opcode = cOpcode;
    using MessageBase::Serialize;

    MessageOf() : MessageBase(cOpcode)
    {
    }

    void SerializeRaw(Wire::Buffer::Writer& aWriter) const noexcept override { Wire::Write(aWriter, static_cast<const TStruct&>(*this)); }
    void DeserializeRaw(Wire::Buffer::Reader& aReader) noexcept override { Wire::Read(aReader, static_cast<TStruct&>(*this)); }

    bool operator==(const MessageOf& acRhs) const noexcept { return static_cast<const TStruct&>(*this) == static_cast<const TStruct&>(acRhs); }
};

// TMessage carrying acStruct.
template <class TMessage> [[nodiscard]] TMessage MessageFrom(const typename TMessage::Payload& acStruct) noexcept
{
    TMessage message;
    static_cast<TMessage::Payload&>(message) = acStruct;
    return message;
}

// A message as the type its opcode names (each is made from its opcode); nothing for another opcode.
template <class T, class TBase> const T* MessageAs(const TBase& acMessage) noexcept
{
    return acMessage.GetOpcode() == T::Opcode ? static_cast<const T*>(&acMessage) : nullptr;
}

// A message as its own type, from the factory's base pointer.
template <class T, class U> std::unique_ptr<T> CastUnique(std::unique_ptr<U> aMessage) noexcept
{
    return std::unique_ptr<T>(static_cast<T*>(aMessage.release()));
}

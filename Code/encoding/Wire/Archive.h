#pragma once

#include "Serialization.h"

#include <array>
#include <bit>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

// A type states its fields once, in wire order, and both archives walk them:
//     template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Id, IsLocked, Bits<8>(Level)); }
// A field is written by its type: bool 1 bit; an integer or an enum a varint; float its bytes; a string
// WriteString's; an array each element; std::optional a presence bit then the value; a type with Fields its fields.
// The wrappers below say anything else; a type no field fits (a variant, a stream with its own state) has a codec:
// WriteValue(Buffer::Writer&, const T&) and ReadValue(Buffer::Reader&, T&), found beside it. kReading lets Fields fix
// up a value it read (an enum past its last), and a field written only for some value of an earlier one is an if on it.
// A value is read whole: a type with Fields is reset first.
namespace Wire
{
// The archive's format version: a stored blob's, which Fields reads its older fields by; else the current one.
inline constexpr uint32_t kCurrentVersion = UINT32_MAX;

// A field in its low N bits (a float: its 32 bits).
template <size_t N, class T> struct BitsField
{
    T& Value;
};
template <size_t N, class T> BitsField<N, T> Bits(T& aValue) noexcept
{
    return {aValue};
}

// An integer written as a varint of TAs (a signed field zero-extended as uint32_t, not sign-extended).
template <class TAs, class T> struct AsField
{
    T& Value;
};
template <class TAs, class T> AsField<TAs, T> As(T& aValue) noexcept
{
    return {aValue};
}

// The elements' own fields, the default for a list (a map: its key, then its value).
struct EachField
{
    template <class TArchive, class T> void operator()(TArchive& aArchive, T& aElement) const noexcept { aArchive(aElement); }
    template <class TArchive, class K, class V> void operator()(TArchive& aArchive, K& aKey, V& aValue) const noexcept { aArchive(aKey, aValue); }
};

// A vector or map behind its count, at most Max (more fails the read); Each writes one element. Clamp: only the first
// Max are written. CountBits: the count in that many bits, else a varint.
template <class T, class TEach> struct ListField
{
    T& Value;
    uint64_t Max;
    TEach Each;
    bool Clamp;
    uint8_t CountBits;
};
template <class T, class TEach = EachField> ListField<T, TEach> List(T& aValue, uint64_t aMax, TEach aEach = {}) noexcept
{
    return {aValue, aMax, aEach, false, 0};
}
template <class T> ListField<T, EachField> ClampedList(T& aValue, uint64_t aMax, uint8_t aCountBits = 0) noexcept
{
    return {aValue, aMax, {}, true, aCountBits};
}

// Bytes behind a varint of their count, at most Max: a blob past WriteString's 64 KB.
struct BlobField
{
    std::string& Value;
    uint64_t Max;
};
inline BlobField Blob(std::string& aValue, uint64_t aMax) noexcept
{
    return {aValue, aMax};
}

// A field another build may not write, at a message's end: read only while a byte remains (padding reads as none).
template <class T> struct TailField
{
    T Value; // a field by reference, or a wrapper
};
template <class T> TailField<T> Tail(T&& aValue) noexcept
{
    return {std::forward<T>(aValue)};
}

// Each value's presence bit (set: not its default), then the present values; an array is its elements. Read, an
// absent value is its default.
template <class... T> struct PresentField
{
    std::tuple<T&...> Values;
};
template <class... T> PresentField<T...> Present(T&... aValues) noexcept
{
    return {std::tie(aValues...)};
}

struct WriteArchive;
template <class T> constexpr bool kHasFields = requires(T& aValue, WriteArchive& aArchive) { aValue.Fields(aArchive); };
template <class T> constexpr bool kIsArray = false;
template <class T, size_t N> constexpr bool kIsArray<std::array<T, N>> = true;
template <class T> constexpr bool kIsOptional = false;
template <class T> constexpr bool kIsOptional<std::optional<T>> = true;
template <class T> constexpr bool kIsMap = false;
template <class K, class V> constexpr bool kIsMap<std::map<K, V>> = true;

// The bits an integer, enum, bool or float is written as.
template <class T> uint64_t ToBits(T aValue) noexcept
{
    if constexpr (std::is_same_v<T, float>)
        return std::bit_cast<uint32_t>(aValue);
    else if constexpr (std::is_enum_v<T>)
        return static_cast<uint64_t>(static_cast<std::underlying_type_t<T>>(aValue));
    else
        return static_cast<uint64_t>(aValue);
}
template <class T> T FromBits(uint64_t aBits) noexcept
{
    if constexpr (std::is_same_v<T, bool>)
        return aBits != 0;
    else if constexpr (std::is_same_v<T, float>)
        return std::bit_cast<float>(static_cast<uint32_t>(aBits));
    else if constexpr (std::is_enum_v<T>)
        return static_cast<T>(static_cast<std::underlying_type_t<T>>(aBits));
    else
        return static_cast<T>(aBits);
}
constexpr uint64_t LowBits(size_t aCount) noexcept
{
    return aCount >= 64 ? ~uint64_t{0} : (uint64_t{1} << aCount) - 1;
}

// Calls acVisit on each of a PresentField's values, an array's elements one by one.
template <class... T, class TVisit> void ForEachPresent(PresentField<T...>& aField, const TVisit& acVisit) noexcept
{
    std::apply(
        [&](auto&... aValues) {
            const auto cOne = [&](auto& aValue) {
                if constexpr (kIsArray<std::remove_cvref_t<decltype(aValue)>>)
                    for (auto& element : aValue)
                        acVisit(element);
                else
                    acVisit(aValue);
            };
            (cOne(aValues), ...);
        },
        aField.Values);
}

struct WriteArchive
{
    static constexpr bool kReading = false;
    static constexpr uint32_t Version = kCurrentVersion;

    explicit WriteArchive(Buffer::Writer& aWriter) noexcept : m_writer(aWriter) {}

    // NOLINTNEXTLINE(cppcoreguidelines-missing-std-forward): Field takes each as an lvalue, a temporary wrapper too
    template <class... T> void operator()(T&&... aFields) noexcept { (Field(aFields), ...); }

    template <class T> void Field(T& aValue) noexcept
    {
        // One Fields serves both ways, so it takes its value mutable: writing only reads it.
        if constexpr (std::is_const_v<T>)
            Field(const_cast<std::remove_const_t<T>&>(aValue)); // NOLINT(cppcoreguidelines-pro-type-const-cast)
        else if constexpr (std::is_same_v<T, bool>)
            Serialization::WriteBool(m_writer, aValue);
        else if constexpr (std::is_integral_v<T> || std::is_enum_v<T>)
            Serialization::WriteVarInt(m_writer, ToBits(aValue));
        else if constexpr (std::is_same_v<T, float>)
            Serialization::WriteFloat(m_writer, aValue);
        else if constexpr (std::is_same_v<T, std::string>)
            Serialization::WriteString(m_writer, aValue);
        else if constexpr (kIsArray<T>)
            for (auto& element : aValue)
                Field(element);
        else if constexpr (kIsOptional<T>)
        {
            Serialization::WriteBool(m_writer, aValue.has_value());
            if (aValue)
                Field(*aValue);
        }
        else if constexpr (kHasFields<T>)
            aValue.Fields(*this);
        else
            WriteValue(m_writer, std::as_const(aValue));
    }
    template <size_t N, class T> void Field(BitsField<N, T>& aField) noexcept { m_writer.WriteBits(ToBits(aField.Value) & LowBits(N), N); }
    template <class TAs, class T> void Field(AsField<TAs, T>& aField) noexcept
    {
        Serialization::WriteVarInt(m_writer, static_cast<uint64_t>(static_cast<TAs>(aField.Value)));
    }
    void Field(BlobField& aField) noexcept
    {
        Serialization::WriteVarInt(m_writer, aField.Value.size());
        m_writer.WriteBytes(std::span<const char>(aField.Value));
    }
    template <class T> void Field(TailField<T>& aField) noexcept { Field(aField.Value); }
    template <class... T> void Field(PresentField<T...>& aField) noexcept
    {
        ForEachPresent(aField, [&](auto& aValue) { Serialization::WriteBool(m_writer, aValue != std::remove_cvref_t<decltype(aValue)>{}); });
        ForEachPresent(aField, [&](auto& aValue) {
            if (aValue != std::remove_cvref_t<decltype(aValue)>{})
                Field(aValue);
        });
    }
    template <class T, class TEach> void Field(ListField<T, TEach>& aField) noexcept
    {
        const uint64_t cCount = aField.Clamp && aField.Value.size() > aField.Max ? aField.Max : aField.Value.size();
        if (aField.CountBits)
            m_writer.WriteBits(cCount & LowBits(aField.CountBits), aField.CountBits);
        else
            Serialization::WriteVarInt(m_writer, cCount);
        uint64_t written = 0;
        for (auto& element : aField.Value)
        {
            if (written++ == cCount)
                break;
            if constexpr (kIsMap<T>)
            {
                auto key = element.first;
                aField.Each(*this, key, element.second);
            }
            else
                aField.Each(*this, element);
        }
    }

private:
    Buffer::Writer& m_writer;
};

struct ReadArchive
{
    static constexpr bool kReading = true;

    explicit ReadArchive(Buffer::Reader& aReader, uint32_t aVersion = kCurrentVersion) noexcept : Version(aVersion), m_reader(aReader) {}

    // NOLINTNEXTLINE(cppcoreguidelines-missing-std-forward): Field takes each as an lvalue, a temporary wrapper too
    template <class... T> void operator()(T&&... aFields) noexcept { (Field(aFields), ...); }

    template <class T> void Field(T& aValue) noexcept
    {
        if constexpr (std::is_same_v<T, bool>)
            aValue = Serialization::ReadBool(m_reader);
        else if constexpr (std::is_integral_v<T> || std::is_enum_v<T>)
            aValue = FromBits<T>(Serialization::ReadVarInt(m_reader));
        else if constexpr (std::is_same_v<T, float>)
            aValue = Serialization::ReadFloat(m_reader);
        else if constexpr (std::is_same_v<T, std::string>)
            aValue = Serialization::ReadString(m_reader);
        else if constexpr (kIsArray<T>)
            for (auto& element : aValue)
                Field(element);
        else if constexpr (kIsOptional<T>)
        {
            aValue.reset();
            if (Serialization::ReadBool(m_reader))
                Field(aValue.emplace());
        }
        else if constexpr (kHasFields<T>)
        {
            aValue = T{};
            aValue.Fields(*this);
        }
        else
            ReadValue(m_reader, aValue);
    }
    template <size_t N, class T> void Field(BitsField<N, T>& aField) noexcept
    {
        uint64_t bits = 0;
        m_reader.ReadBits(bits, N);
        aField.Value = FromBits<T>(bits);
    }
    template <class TAs, class T> void Field(AsField<TAs, T>& aField) noexcept
    {
        aField.Value = static_cast<T>(static_cast<TAs>(Serialization::ReadVarInt(m_reader)));
    }
    void Field(BlobField& aField) noexcept
    {
        aField.Value.assign(Serialization::ReadCount(m_reader, aField.Max), '\0');
        m_reader.ReadBytes(std::span(aField.Value));
    }
    template <class T> void Field(TailField<T>& aField) noexcept
    {
        if constexpr (std::is_lvalue_reference_v<T>)
            aField.Value = std::remove_reference_t<T>{};
        // A flag needs one bit (a last byte's padding reads false), anything else a byte.
        if (m_reader.BitsLeft() >= (std::is_same_v<std::remove_cvref_t<T>, bool> ? 1u : 8u))
            Field(aField.Value);
    }
    template <class... T> void Field(PresentField<T...>& aField) noexcept
    {
        uint64_t present = 0;
        size_t count = 0;
        ForEachPresent(aField, [&](auto&) { present |= uint64_t(Serialization::ReadBool(m_reader)) << count++; });
        size_t index = 0;
        ForEachPresent(aField, [&](auto& aValue) {
            if (present & (uint64_t{1} << index++))
                Field(aValue);
            else
                aValue = std::remove_cvref_t<decltype(aValue)>{};
        });
    }
    template <class T, class TEach> void Field(ListField<T, TEach>& aField) noexcept
    {
        uint64_t count = 0;
        if (!aField.CountBits)
            count = Serialization::ReadCount(m_reader, aField.Max);
        else if (m_reader.ReadBits(count, aField.CountBits) && count > aField.Max)
        {
            m_reader.Fail();
            count = 0;
        }
        aField.Value.clear();
        if constexpr (kIsMap<T>)
            for (uint64_t i = 0; i < count; ++i)
            {
                typename T::key_type key{};
                typename T::mapped_type value{};
                aField.Each(*this, key, value);
                aField.Value.insert_or_assign(key, std::move(value));
            }
        else
        {
            aField.Value.resize(count);
            for (auto& element : aField.Value)
                aField.Each(*this, element);
        }
    }

    const uint32_t Version;

private:
    Buffer::Reader& m_reader;
};

// A value through its fields (or its codec); read from bytes of aVersion's format.
template <class T> void Write(Buffer::Writer& aWriter, const T& acValue) noexcept
{
    WriteArchive archive(aWriter); // NOLINT(misc-const-correctness): its non-const call on the dependent value is not seen
    archive(acValue);
}
template <class T> void Read(Buffer::Reader& aReader, T& aValue, uint32_t aVersion = kCurrentVersion) noexcept
{
    ReadArchive archive(aReader, aVersion); // NOLINT(misc-const-correctness): as above
    archive(aValue);
}

// A value as bytes of its own (a record's part, a blob a save keeps), and back: false for no bytes, or not its bytes.
template <class T> [[nodiscard]] std::string ToBytes(const T& acValue) noexcept
{
    Buffer buffer;
    Buffer::Writer writer(&buffer);
    Write(writer, acValue);
    return buffer.ToString(writer.Size());
}
template <class T> [[nodiscard]] bool FromBytes(std::string_view aBytes, T& aValue) noexcept
{
    if (aBytes.empty())
        return false;
    Buffer::Reader reader(aBytes);
    Read(reader, aValue);
    return !reader.Failed();
}

// A value as its receiver gets it: written and read back (what a quantized field keeps).
template <class T> [[nodiscard]] T Quantized(const T& acValue, size_t aBytes = 0) noexcept
{
    Buffer buffer(aBytes); // aBytes: about what it takes, for one small allocation
    Buffer::Writer writer(&buffer);
    Write(writer, acValue);
    Buffer::Reader reader(buffer.First(writer.Size()));
    T value{};
    Read(reader, value);
    return value;
}
} // namespace Wire

#pragma once

// Fills a message's fields with distinct values, the same every run: the recorded bytes depend on it, so changing a
// value here means recording again from serializers known to be right.
#include <Wire/Archive.h>

#include <string>
#include <type_traits>

struct FillArchive
{
    static constexpr bool kReading = true;
    static constexpr uint32_t Version = Wire::kCurrentVersion;

    // NOLINTNEXTLINE(cppcoreguidelines-missing-std-forward): Field takes each as an lvalue, a temporary wrapper too
    template <class... T> void operator()(T&&... aFields) noexcept { (Field(aFields), ...); }

    // Whether the outermost value had fields or a fill of its own.
    [[nodiscard]] bool Filled() const noexcept { return m_filled; }

    // A distinct integer, never 0, wider than a byte.
    uint64_t Next() noexcept { return (m_counter++ * 0x1011) | 1; }

    template <class T> void Field(T& aValue) noexcept
    {
        const bool cOuter = m_depth++ == 0;
        if constexpr (std::is_same_v<T, bool>)
            aValue = (m_counter++ % 2) == 1;
        else if constexpr (std::is_enum_v<T>)
            aValue = static_cast<T>(m_enumValue);
        else if constexpr (std::is_integral_v<T> && std::is_signed_v<T>)
            aValue = static_cast<T>(-static_cast<int64_t>(Next() & 0x7FFFFFFF));
        else if constexpr (std::is_integral_v<T>)
            aValue = static_cast<T>(Next());
        else if constexpr (std::is_floating_point_v<T>)
            aValue = static_cast<T>(m_counter++) + T(0.25);
        else if constexpr (std::is_same_v<T, std::string>)
            aValue = "s" + std::to_string(m_counter++);
        else if constexpr (Wire::kIsArray<T>)
            for (auto& element : aValue)
                Field(element);
        else if constexpr (Wire::kIsOptional<T>)
            Field(aValue.emplace());
        // A fill of its own first: the values its Fields cannot make (a variant, a field another gates).
        else if constexpr (requires { FillValue(*this, aValue); })
        {
            FillValue(*this, aValue);
            m_filled |= cOuter;
        }
        else if constexpr (Wire::kHasFields<T>)
        {
            aValue.Fields(*this);
            m_filled |= cOuter;
        }
        --m_depth;
    }
    template <size_t N, class T> void Field(Wire::BitsField<N, T>& aField) noexcept
    {
        if constexpr (std::is_enum_v<T> || std::is_same_v<T, bool>)
            Field(aField.Value);
        else
            aField.Value = static_cast<T>(N >= 64 ? Next() : Next() & ((uint64_t{1} << N) - 1));
    }
    template <class TAs, class T> void Field(Wire::AsField<TAs, T>& aField) noexcept { Field(aField.Value); }
    void Field(Wire::BlobField& aField) noexcept { Field(aField.Value); }
    template <class T> void Field(Wire::TailField<T>& aField) noexcept { Field(aField.Value); }
    template <class... T> void Field(Wire::PresentField<T...>& aField) noexcept
    {
        Wire::ForEachPresent(aField, [&](auto& aValue) { Field(aValue); });
    }
    // A quantized float: a value its steps keep.
    template <size_t N, class T> void Field(Wire::FixedField<N, T>& aField) noexcept
    {
        if constexpr (std::is_same_v<T, float>)
            aField.Value = static_cast<float>(m_counter++ % 8) + 0.25f;
    }
    template <class T, class TEach> void Field(Wire::ListField<T, TEach>& aField) noexcept
    {
        const uint64_t cCount = aField.Max < 2 ? aField.Max : 2;
        const uint64_t cEnum = m_enumValue;
        aField.Value.clear();
        for (uint64_t i = 0; i < cCount; ++i)
        {
            // Each element its own enum value: a conditional field shows in one.
            m_enumValue = i + 1;
            if constexpr (Wire::kIsMap<T>)
            {
                typename T::key_type key{};
                typename T::mapped_type value{};
                (*this)(key, value);
                aField.Value.insert_or_assign(key, std::move(value));
            }
            else
                aField.Each(*this, aField.Value.emplace_back());
        }
        m_enumValue = cEnum;
    }

private:
    uint64_t m_counter = 1;
    uint64_t m_enumValue = 1;
    int m_depth = 0;
    bool m_filled = false;
};

// Face tints have a bounded field count.
inline void FillValue(FillArchive& aFill, Tints& aValue)
{
    for (int i = 0; i < 2; ++i)
    {
        auto& entry = aValue.Entries.emplace_back();
        aFill(entry.Name, entry.Alpha, entry.Color, entry.Type);
    }
}


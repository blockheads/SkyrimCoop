#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Wire
{
    // Bytes a message is written into; a Writer grows it.
    struct Buffer
    {
        Buffer() noexcept = default;
        explicit Buffer(size_t aSize) : m_data(aSize) {}
        explicit Buffer(std::span<const uint8_t> aData) : m_data(aData.begin(), aData.end()) {}

        uint8_t operator[](size_t aIndex) const noexcept { return m_data[aIndex]; }
        uint8_t& operator[](size_t aIndex) noexcept { return m_data[aIndex]; }

        [[nodiscard]] size_t GetSize() const noexcept { return m_data.size(); }
        void Resize(size_t aSize) { m_data.resize(aSize); }

        [[nodiscard]] const uint8_t* GetData() const noexcept { return m_data.data(); }
        [[nodiscard]] uint8_t* GetWriteData() noexcept { return m_data.data(); }
        // The first aSize bytes (a Writer's Size()) as a string (a save, a record part).
        [[nodiscard]] std::string ToString(size_t aSize) const { return {First(aSize).begin(), First(aSize).end()}; }
        // The first aSize bytes (a Writer's Size()).
        [[nodiscard]] std::span<const uint8_t> First(size_t aSize) const noexcept { return std::span(m_data).first(aSize); }
        [[nodiscard]] std::span<uint8_t> First(size_t aSize) noexcept { return std::span(m_data).first(aSize); }

        // Reads bits and whole bytes from bytes it does not own.
        struct Reader
        {
            explicit Reader(std::span<const uint8_t> aData) noexcept : m_data(aData) {}
            explicit Reader(const Buffer* apBuffer) noexcept : m_data(apBuffer->m_data) {}
            // Bytes held in a string (a save, a record part).
            explicit Reader(std::string_view aBytes) noexcept;

            bool ReadBits(uint64_t& aDestination, size_t aCount);
            // Whole bytes from the next whole byte, into any one-byte type (uint8_t, char).
            template <class T>
                requires(sizeof(T) == 1)
            bool ReadBytes(std::span<T> aDestination)
            {
                const auto cBytes = Take(aDestination.size());
                if (!cBytes)
                    return false;
                std::ranges::transform(*cBytes, aDestination.begin(), [](uint8_t aByte) { return static_cast<T>(aByte); });
                return true;
            }
            bool ReadBytes(std::span<uint8_t> aDestination) { return ReadBytes<uint8_t>(aDestination); }

            [[nodiscard]] bool Eof() const noexcept { return m_bitPosition >= m_data.size() * 8; }
            // Bytes read so far, the last partly read one included.
            [[nodiscard]] size_t Size() const noexcept { return (m_bitPosition + 7) / 8; }
            [[nodiscard]] size_t GetBytePosition() const noexcept { return m_bitPosition / 8; }
            [[nodiscard]] size_t GetBitPosition() const noexcept { return m_bitPosition; }
            [[nodiscard]] size_t BitsLeft() const noexcept { return m_bitPosition >= m_data.size() * 8 ? 0 : m_data.size() * 8 - m_bitPosition; }

            // Set by a read past the end or a bad value; it stays set.
            [[nodiscard]] bool Failed() const noexcept { return m_failed; }
            void Fail() noexcept { m_failed = true; }

        private:
            // The next aCount whole bytes, the position past them; nothing (and Failed) past the end.
            std::optional<std::span<const uint8_t>> Take(size_t aCount) noexcept;

            std::span<const uint8_t> m_data;
            size_t m_bitPosition = 0;
            bool m_failed = false;
        };

        // Writes bits and whole bytes: into a Buffer, growing it, or into fixed bytes, failing past their end.
        struct Writer
        {
            explicit Writer(Buffer* apBuffer) noexcept : m_pBuffer(apBuffer) {}
            explicit Writer(std::span<uint8_t> aData) noexcept : m_fixed(aData) {}

            bool WriteBits(uint64_t aData, size_t aCount);
            // Whole bytes from the next whole byte, from any one-byte type (uint8_t, char).
            template <class T>
                requires(sizeof(T) == 1)
            bool WriteBytes(std::span<const T> aSource)
            {
                const auto cBytes = Place(aSource.size());
                if (!cBytes)
                    return false;
                std::ranges::transform(aSource, cBytes->begin(), [](T aByte) { return static_cast<uint8_t>(aByte); });
                return true;
            }
            bool WriteBytes(std::span<const uint8_t> aSource) { return WriteBytes<uint8_t>(aSource); }

            // Bytes written so far, the last partly written one included.
            [[nodiscard]] size_t Size() const noexcept { return (m_bitPosition + 7) / 8; }
            [[nodiscard]] size_t GetBytePosition() const noexcept { return m_bitPosition / 8; }
            [[nodiscard]] size_t GetBitPosition() const noexcept { return m_bitPosition; }

        private:
            // Room for aBytes more from the current byte.
            bool Reserve(size_t aBytes);
            // The next aCount whole bytes to write, the position past them; nothing when they do not fit.
            std::optional<std::span<uint8_t>> Place(size_t aCount);
            std::span<uint8_t> Bytes() noexcept { return m_pBuffer ? std::span(m_pBuffer->m_data) : m_fixed; }

            Buffer* m_pBuffer = nullptr;
            std::span<uint8_t> m_fixed;
            size_t m_bitPosition = 0;
        };

    private:
        std::vector<uint8_t> m_data;
    };
}

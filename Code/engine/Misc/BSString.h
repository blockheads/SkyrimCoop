#pragma once

struct BSString
{
    BSString() = default;
    ~BSString();

    [[nodiscard]] const char* AsAscii() const { return data; }
    // BSString::Set (439876): a copy of acpText (aLength 0: up to its end); false when empty.
    bool Set(const char* acpText, uint32_t aLength = 0) noexcept;

private:
    const char* data{nullptr};
    uint16_t length{0};
    uint16_t capacity{0};
};

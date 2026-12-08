#pragma once

#include <Forms/TESForm.h>

// A message form (MESG; CommonLibSSE-NG BGSMessage, papyrus::Message::Show 55255).
struct BGSMessage : TESForm
{
    uint8_t pad20[0x60 - sizeof(TESForm)]{};
    uint32_t flags{};       // 60, bit 0 (kMessageBox): modal MessageBoxMenu vs HUD notification
    uint32_t displayTime{}; // 64

    [[nodiscard]] bool IsMessageBox() const noexcept { return (flags & 1u) != 0; }
};
static_assert(offsetof(BGSMessage, flags) == 0x60 && sizeof(BGSMessage) == 0x68);

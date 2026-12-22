#include <Forms/TESForm.h>
#include <Functions/SaveLoad.h>
#include <Hooks/Initializer.h>
#include <Intercepts/FormIds.h>
#include <Play/SaveGate.h>
#include <RTTI.h>
#include <SaveLoad.h>
#include <ScopedSet.h>
#include <TESObjectREFR.h>
#include <TestHarness/Play/WorldReads.h>
#include <adapters/Saves/FormState.h>
#include <cstring>
#include <string>

namespace TestHarness::Scenery
{
namespace
{
constexpr uint32_t kLimit = 1u << 20;

// NPC sections use the rewrite's four-byte IDs so games with different save indices can compare them.
struct Section
{
    BGSSaveFormBuffer& buffer;
    bool valid{true};
};
thread_local Section* s_section{};

bool WriteId(BGSSaveFormBuffer* apBuffer, uint64_t aId, const TESForm* apForm)
{
    if (!s_section || apBuffer != &s_section->buffer)
        return Coop::Native::FormState::WriteId(apBuffer, aId, apForm);

    const uint32_t id = apForm ? apForm->formID : static_cast<uint32_t>(aId);
    const auto start = apBuffer->position;
    if (start > apBuffer->capacity || start > kLimit - sizeof(id))
    {
        s_section->valid = false;
        return true;
    }
    const auto end = start + static_cast<uint32_t>(sizeof(id));
    if (end > apBuffer->capacity)
        apBuffer->Reserve(end);
    if (!apBuffer->buffer || end > apBuffer->capacity)
    {
        s_section->valid = false;
        return true;
    }
    std::memcpy(apBuffer->buffer + start, &id, sizeof(id));
    apBuffer->position = end;
    return true;
}

// RunAll follows Runtime::ConnectHooks, before hook commit. Only the harness's exact NPC buffer diverges.
Hooks::Initializer s_sections([] {
    Hooks::SetFormIdCallbacks({&WriteId, &Coop::Native::FormState::ReadId});
});

bool SaveNpc(TESForm& aForm, BGSSaveFormBuffer& aBuffer)
{
    Section section{aBuffer};
    const ScopedSet active(s_section, &section);
    // Probe both writers on this buffer. An unhooked native index takes three bytes.
    ENGINE_FUNCTION(writeId, 36047);
    ENGINE_FUNCTION(writeForm, 36048);
    if (!writeId.Get() || !writeForm.Get())
        return false;
    writeId(&aBuffer, 0);
    if (!section.valid || aBuffer.position != sizeof(uint32_t))
        return false;
    writeForm(&aBuffer, &aForm);
    if (!section.valid || aBuffer.position != 2 * sizeof(uint32_t))
        return false;
    aBuffer.position = 0;
    aForm.Save(&aBuffer);
    return section.valid;
}

std::string Hex(std::string_view aBytes)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string hex(aBytes.size() * 2, '0');
    size_t index{};
    for (const char value : aBytes)
    {
        const auto byte = static_cast<uint8_t>(value);
        hex[index++] = digits[byte >> 4];
        hex[index++] = digits[byte & 15];
    }
    return hex;
}

Json Save(TESForm& aForm, uint32_t aFlags)
{
    BGSSaveFormBuffer buffer;
    buffer.SetHeader(aForm.formID, aFlags, static_cast<uint8_t>(aForm.formType), BGSSaveLoadGame::CurrentVersion());
    buffer.form = &aForm;
    if (aForm.formType == FormType::Npc)
    {
        if (!SaveNpc(aForm, buffer))
            return Error("NPC form ID writers unavailable or section too large");
    }
    else
        aForm.Save(&buffer);
    if (buffer.position > buffer.capacity || buffer.position > kLimit || (buffer.position && !buffer.buffer))
        return Error("invalid native form buffer");

    const std::string_view bytes(buffer.buffer ? buffer.buffer : "", buffer.position);
    return {{"ok", true}, {"form", aForm.formID}, {"flags", aFlags}, {"data", Hex(bytes)}};
}
} // namespace

Json FormBuffer(const Json& aRequest)
{
    auto* game = BGSSaveLoadGame::Get();
    if (!game || !game->saveLoadChanges || game->IsSavingOrLoading())
        return Error("native save data unavailable or busy");
    const auto id = Number(aRequest.at("form"));
    auto* form = id && *id ? TESForm::GetById(*id) : nullptr;
    if (form && aRequest.value("base", false))
    {
        const auto* ref = Cast<TESObjectREFR>(form);
        form = ref && !ref->IsDeleted() && !ref->IsStillLoading() ? ref->baseForm : nullptr;
    }
    if (!form || form->IsDeleted() || form->IsStillLoading())
        return Error("no such loaded form");
    const auto flags = aRequest.contains("flags") ? Number(aRequest.at("flags")) : form->GetChangeFlags();
    if (!flags)
        return Error("invalid change flags");
    return Save(*form, *flags);
}
} // namespace TestHarness::Scenery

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
#include <adapters/World/WorldRefs.h>
#include <cstring>
#include <string>
#include <utility>

namespace TestHarness::Scenery
{
namespace
{
constexpr uint32_t kLock = TESObjectREFR::CHANGE_OBJECT_EXTRA_LOCK;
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

// LoadDataEndian (36005) has no bounds check. Only replay the last native lock capture on that same door.
struct SavedLock
{
    uint64_t world{};
    Coop::SaveMode mode{};
    const void* changes{};
    Coop::ObjectAddress door{};
    std::string bytes;
};
SavedLock s_lock;

Json Save(TESForm& aForm, uint32_t aFlags, const BGSSaveLoadGame& aGame)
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
    if (aForm.formType == FormType::Reference && aFlags == kLock)
    {
        s_lock = {};
        auto& ref = static_cast<TESObjectREFR&>(aForm);
        if (!ref.IsTemporary() && ref.baseForm && ref.baseForm->formType == FormType::Door && !bytes.empty())
        {
            const auto handle = ref.GetHandle().handle.iBits;
            const auto access = Coop::Runtime::Access();
            if (handle)
                s_lock = {access->world, access->mode, aGame.saveLoadChanges, {ref.formID, handle}, std::string(bytes)};
        }
    }
    return {{"ok", true}, {"form", aForm.formID}, {"flags", aFlags}, {"data", Hex(bytes)}};
}

Json Load(TESForm& aForm, uint32_t aFlags, const Json& aData, BGSSaveLoadGame& aGame)
{
    const auto access = Coop::Runtime::Access();
    if (aFlags != kLock || s_lock.door.form != aForm.formID || s_lock.bytes.empty() ||
        s_lock.world != access->world || s_lock.mode != access->mode || s_lock.changes != aGame.saveLoadChanges ||
        !aData.is_string() || aData != Hex(s_lock.bytes))
        return Error("form_load requires the last door lock saved in this world");
    const Coop::Native::HeldObject door(s_lock.door);
    auto* ref = door.Get();
    if (!ref || ref != &aForm || ref->baseForm->formType != FormType::Door || !ref->GetNiNode())
        return Error("saved door no longer loaded");

    const auto saved = std::exchange(s_lock, {});
    BGSLoadFormBuffer buffer;
    buffer.formId = ref->formID;
    buffer.form = ref;
    buffer.changeFlags = kLock;
    buffer.version = BGSSaveLoadGame::CurrentVersion();
    buffer.SetData(saved.bytes.data(), static_cast<uint32_t>(saved.bytes.size()));
    const bool clear = aGame.BeginLoading();
    ref->formFlags |= TESForm::STILL_LOADING;
    ref->Load(&buffer);
    const bool consumed = buffer.position == buffer.size;
    buffer.SetData(nullptr, 0); // 35567 supplies only the header to Init and Finish.
    ref->InitLoadGame(&buffer);
    if (!ref->IsDeleted())
        ref->FinishLoadGame(&buffer);
    ref->formFlags &= ~TESForm::STILL_LOADING;
    aGame.EndLoading(clear);
    if (!consumed || ref->IsDeleted())
        return Error("native door lock load failed");
    return {{"ok", true}};
}
} // namespace

Json FormBuffer(const Json& aRequest, bool aLoad)
{
    auto* game = BGSSaveLoadGame::Get();
    if (!game || !game->saveLoadChanges || game->IsSavingOrLoading())
        return Error("native save data unavailable or busy");
    const auto id = Number(aRequest.at("form"));
    auto* form = id && *id ? TESForm::GetById(*id) : nullptr;
    if (form && !aLoad && aRequest.value("base", false))
    {
        const auto* ref = Cast<TESObjectREFR>(form);
        form = ref && !ref->IsDeleted() && !ref->IsStillLoading() ? ref->baseForm : nullptr;
    }
    if (!form || form->IsDeleted() || form->IsStillLoading())
        return Error("no such loaded form");
    const auto flags = aLoad || aRequest.contains("flags") ? Number(aRequest.at("flags")) : form->GetChangeFlags();
    if (!flags)
        return Error("invalid change flags");
    return aLoad ? Load(*form, *flags, aRequest.at("data"), *game) : Save(*form, *flags, *game);
}
} // namespace TestHarness::Scenery

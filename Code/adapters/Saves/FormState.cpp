#include <Forms/TESForm.h>
#include <Functions/SaveLoad.h>
#include <SaveLoad.h>
#include <ScopedSet.h>
#include <adapters/Saves/FormState.h>
#include <algorithm>
#include <bit>
#include <cstring>
#include <span>

namespace Coop::Native::FormState
{
namespace
{
constexpr uint8_t kVersion = 78;
constexpr uint32_t kPlayerBase = 7;
constexpr uint32_t kLimit = 1u << 20;
constexpr uint32_t kIdSize = sizeof(uint32_t);
static_assert(std::endian::native == std::endian::little);

Checks s_checks{};

// Even on this thread a cell unload can use another buffer with Skyrim's three-byte indices.
struct Operation
{
    BGSSaveFormBuffer* saving{};
    BGSLoadFormBuffer* loading{};
    size_t written{}; // Every reference, even a null hotkey, must have passed through a writer.
    bool valid{true};
};
thread_local Operation* s_operation{};

BGSSaveLoadGame* Available()
{
    auto* game = BGSSaveLoadGame::Get();
    return game && !game->IsSavingOrLoading() && BGSSaveLoadGame::CurrentVersion() == kVersion ? game : nullptr;
}

bool PlayerBase(const TESForm& aBase)
{
    return aBase.formID == kPlayerBase && aBase.formType == FormType::Npc && !aBase.IsDeleted() &&
           !aBase.IsStillLoading();
}

std::string_view Saved(const BGSSaveFormBuffer& aBuffer)
{
    if (!aBuffer.buffer || aBuffer.position > aBuffer.capacity || aBuffer.position > kLimit)
        return {};
    return {aBuffer.buffer, aBuffer.position};
}

// 36005 and the string readers do not check bounds. Never enter them with unverified bytes or a missing
// 36000 detour. A null reference occupies four bytes here, three in Skyrim's ordinary loader.
bool Prepare(BGSLoadFormBuffer& aBuffer, std::string_view aBytes)
{
    ENGINE_FUNCTION(readId, 36000);
    static constexpr std::array<char, kIdSize> nullId{};
    aBuffer.version = kVersion;
    aBuffer.SetData(nullId.data(), kIdSize);
    uint32_t id{};
    if (!readId.Get() || readId(&aBuffer, id) || aBuffer.position != kIdSize || id)
        return false;
    aBuffer.SetData(aBytes.data(), static_cast<uint32_t>(aBytes.size()));
    return true;
}
} // namespace

void SetChecks(Checks aChecks)
{
    s_checks = aChecks;
}

bool WriteId(BGSSaveFormBuffer* apBuffer, uint64_t aId, const TESForm* apForm)
{
    if (!s_operation || !apBuffer || s_operation->saving != apBuffer)
        return false;
    const uint32_t id = apForm ? apForm->formID : static_cast<uint32_t>(aId);
    const auto position = apBuffer->position;
    if (id >= 0xff000000 || position > kLimit - kIdSize || position > apBuffer->capacity)
    {
        s_operation->valid = false;
        return true;
    }
    const auto end = position + kIdSize;
    if (end > apBuffer->capacity)
        apBuffer->Reserve(end);
    if (!apBuffer->buffer || end > apBuffer->capacity)
    {
        s_operation->valid = false;
        return true;
    }
    std::memcpy(apBuffer->buffer + position, &id, kIdSize);
    apBuffer->position = end;
    ++s_operation->written;
    return true;
}

std::optional<bool> ReadId(BGSLoadFormBuffer* apBuffer, uint32_t& aId)
{
    if (!s_operation || !apBuffer || s_operation->loading != apBuffer)
        return {};
    if (apBuffer->buffer && apBuffer->size <= apBuffer->capacity && apBuffer->position <= apBuffer->size &&
        apBuffer->size - apBuffer->position >= kIdSize)
    {
        std::memcpy(&aId, apBuffer->buffer + apBuffer->position, kIdSize);
        apBuffer->position += kIdSize;
        if (aId < 0xff000000)
            return false; // Null is a valid reference. True means a reference was lost.
    }
    aId = 0;
    s_operation->valid = false;
    return true;
}

bool Save(const TESForm& aBase, std::string& aBytes)
{
    if (!s_checks.base || !Available() || !PlayerBase(aBase))
        return false;
    BGSSaveFormBuffer buffer;
    buffer.SetHeader(aBase.formID, kBaseFlags, static_cast<uint8_t>(aBase.formType), kVersion);
    buffer.form = const_cast<TESForm*>(&aBase);
    Operation ids{.saving = &buffer};
    const ScopedSet scope(s_operation, &ids);
    aBase.Save(&buffer);
    if (!ids.valid)
        return false;
    const auto data = Saved(buffer);
    std::vector<std::pair<uint32_t, uint8_t>> forms;
    const auto skills = s_checks.base(data, forms);
    if (!skills || forms.size() != ids.written)
        return false;
    aBytes.assign(data);
    // 24777 leaves five bytes of its stack in the 52-byte skills block.
    const auto block = std::span(aBytes).subspan(*skills, 52);
    std::ranges::fill(block.subspan(0x2a, 2), '\0');
    std::ranges::fill(block.subspan(0x31, 3), '\0');
    return true;
}

bool Load(TESForm& aBase, std::string_view aBytes)
{
    auto* game = Available();
    if (!game || !s_checks.base || !PlayerBase(aBase) || aBytes.size() > kLimit)
    {
        const auto* native = BGSSaveLoadGame::Get();
        spdlog::warn("Base load refused: saving or loading {}, version {}, checks {}, player base {}, {} bytes",
                     native && native->IsSavingOrLoading(), BGSSaveLoadGame::CurrentVersion(), s_checks.base != nullptr,
                     PlayerBase(aBase), aBytes.size());
        return false;
    }
    std::vector<std::pair<uint32_t, uint8_t>> forms;
    if (!s_checks.base(aBytes, forms))
    {
        spdlog::warn("Base load refused: the saved base does not parse");
        return false;
    }
    for (const auto& [id, type] : forms)
    {
        if (!id)
            continue;
        const auto* form = TESForm::GetById(id);
        if (!form || form->formID != id || form->IsDeleted() || static_cast<uint8_t>(form->formType) != type)
        {
            spdlog::warn("Base load refused: form {:08X} of type {} is {}{}", id, type,
                         !form ? "missing" : form->IsDeleted() ? "deleted" : "of type ",
                         form && !form->IsDeleted() ? static_cast<int>(form->formType) : -1);
            return false;
        }
    }
    BGSLoadFormBuffer buffer;
    Operation ids{.loading = &buffer};
    const ScopedSet scope(s_operation, &ids);
    if (!Prepare(buffer, aBytes))
    {
        spdlog::warn("Base load refused: the reference reader is not ready");
        return false;
    }
    buffer.formId = aBase.formID;
    buffer.form = &aBase;
    buffer.changeFlags = kBaseFlags;
    const bool wasClear = game->BeginLoading();
    aBase.formFlags |= TESForm::STILL_LOADING;
    aBase.Load(&buffer);
    const bool consumed = buffer.position == buffer.size;
    const auto position = buffer.position;
    // 35567 gives Init and Finish the header alone.
    buffer.SetData(nullptr, 0);
    aBase.InitLoadGame(&buffer);
    if (!aBase.IsDeleted())
        aBase.FinishLoadGame(&buffer);
    aBase.formFlags &= ~TESForm::STILL_LOADING;
    game->EndLoading(wasClear);
    if (!consumed || !ids.valid || aBase.IsDeleted())
        spdlog::warn("Base load failed: read {} of {} bytes, references valid {}, deleted {}", position,
                     aBytes.size(), ids.valid, aBase.IsDeleted());
    return consumed && ids.valid && !aBase.IsDeleted();
}

bool SaveGlobal(uint32_t aType, std::string& aBytes)
{
    if (!s_checks.global || !Available() || std::ranges::find(kGlobals, aType) == kGlobals.end())
        return false;
    ENGINE_FUNCTION(saveGlobal, 35639);
    BGSSaveFormBuffer buffer;
    Operation ids{.saving = &buffer};
    const ScopedSet scope(s_operation, &ids);
    if (!saveGlobal(aType, &buffer) || !ids.valid)
        return false;
    const auto data = Saved(buffer);
    std::vector<uint32_t> favorites;
    if (!s_checks.global(aType, data, favorites) || favorites.size() != ids.written)
        return false;
    aBytes.assign(data);
    return true;
}

bool LoadGlobal(uint32_t aType, std::string_view aBytes)
{
    auto* game = Available();
    std::vector<uint32_t> favorites;
    if (!game || !s_checks.global || aBytes.size() > kLimit || !s_checks.global(aType, aBytes, favorites))
        return false;
    for (const auto id : favorites)
    {
        if (!id)
            continue;
        const auto* form = TESForm::GetById(id);
        if (!form || form->formID != id || form->IsDeleted() ||
            (form->formType != FormType::Spell && form->formType != FormType::Shout))
            return false;
    }
    ENGINE_FUNCTION(loadGlobal, 35642);
    BGSLoadFormBuffer buffer;
    Operation ids{.loading = &buffer};
    const ScopedSet scope(s_operation, &ids);
    if (!Prepare(buffer, aBytes))
        return false;
    const bool wasClear = game->BeginLoading();
    const bool loaded = loadGlobal(aType, &buffer);
    game->EndLoading(wasClear);
    return loaded && ids.valid && buffer.position == buffer.size;
}
} // namespace Coop::Native::FormState

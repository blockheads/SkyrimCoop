#include <SaveLoad.h>
#include <items/Overrides.h>

#include <Forms/TESForm.h>


#include <core/FormIds.h>
#include <HookSwitch.h>
#include <Hooks/Sides.h>
#include <Functions/SaveLoad.h>
#include <WorldCalls.h>

using Wire::Serialization;


namespace
{
struct BGSSaveFormBuffer_WriteFormId : Hooks::Detour<36048>
{
    static void Hook(BGSSaveFormBuffer* apThis, TESForm* apForm)
    {
        if (!ScopedSaveLoadOverride::IsOverriden())
        {
            Real(apThis, apForm);
            return;
        }

        WorldCalls::WriteId(*apThis, apForm ? apForm->formID : 0);
    }
};

struct BGSSaveFormBuffer_WriteId : Hooks::Detour<36047>
{
    static void Hook(BGSSaveFormBuffer* apThis, uint64_t aId)
    {
        if (!ScopedSaveLoadOverride::IsOverriden())
        {
            Real(apThis, aId);
            return;
        }

        WorldCalls::WriteId(*apThis, aId & 0xFFFFFFFF);
    }
};

struct BGSLoadFormBuffer_LoadFormId : Hooks::Detour<36000>
{
    static bool Hook(BGSLoadFormBuffer* apThis, uint32_t& aFormId)
    {
        if (!ScopedSaveLoadOverride::IsOverriden())
        {
            return Real(apThis, aFormId);
        }

        Wire::Buffer::Reader reader(std::span(reinterpret_cast<const uint8_t*>(apThis->buffer + apThis->position), apThis->size - apThis->position));

        const uint32_t modId = Serialization::ReadVarInt(reader) & 0xFFFFFFFF;
        const uint32_t baseId = Serialization::ReadVarInt(reader) & 0xFFFFFFFF;

        aFormId = 0;

        if (modId != 0 || baseId != 0)
            aFormId = ToGame(GameId(modId, baseId));

        apThis->position += reader.Size() & 0xFFFFFFFF;

        // As the engine's: true for a reference whose form is gone.
        return (modId != 0 || baseId != 0) && aFormId == 0;
    }
};

Hooks::Initializer s_saveLoadHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<BGSLoadFormBuffer_LoadFormId>();
        Hooks::Install<BGSSaveFormBuffer_WriteFormId>();
        Hooks::Install<BGSSaveFormBuffer_WriteId>();
    });
} // namespace

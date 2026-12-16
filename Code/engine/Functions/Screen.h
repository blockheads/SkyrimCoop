#pragma once
#include <EngineFunction.h>
#include <cstddef>
#include <cstdint>

struct BSFixedString;
struct IMessageBoxCallback;
struct ImageSpaceModifierInstanceForm;
struct TESForm;
struct TESObjectREFR;
template <class T> struct GameArray;

// Borrowed BSStrings. 442726 copies the body and the 16-byte rows before it returns.
struct MessageText
{
    const char* text{};
    uint16_t length{}, capacity{};
};
static_assert(sizeof(MessageText) == 0x10 && offsetof(MessageText, length) == 8);
using MessageButtons = GameArray<MessageText>;

ENGINE_SIGNATURE(442726,
                 bool(const MessageText*, IMessageBoxCallback**, uint8_t, uint32_t, int32_t, const MessageButtons*));

// Screen-only Papyrus callbacks, called with no waiting stack. These use the static tag or form in the third slot.
ENGINE_SIGNATURE(55256,
                 void(void*, uint32_t, TESForm*, const BSFixedString&, float, float, int32_t)); // ShowAsHelpMessage
ENGINE_SIGNATURE(55272, void(void*, uint32_t, void*, const BSFixedString&));                    // ResetHelpMessage
ENGINE_SIGNATURE(55273, void(void*, uint32_t, TESForm*));                                       // MusicType.Add
ENGINE_SIGNATURE(55274, void(void*, uint32_t, TESForm*));                                       // MusicType.Remove
ENGINE_SIGNATURE(55454, void(void*, uint32_t, void*, bool, bool, bool, bool, bool, bool, bool, bool,
                             int32_t)); // DisablePlayerControls
ENGINE_SIGNATURE(55455, void(void*, uint32_t, void*, bool, bool, bool, bool, bool, bool, bool, bool,
                             int32_t));                                          // EnablePlayerControls
ENGINE_SIGNATURE(55456, void(void*, uint32_t, void*, bool, bool, float, float)); // FadeOutGame
ENGINE_SIGNATURE(55488, void(void*, uint32_t, void*, const BSFixedString&, bool, bool, bool, bool)); // PlayBink
ENGINE_SIGNATURE(55494, void(void*, uint32_t, void*, TESObjectREFR*, float, float));                 // ShakeCamera
ENGINE_SIGNATURE(55495, void(void*, uint32_t, void*, float, float, float));                          // ShakeController
ENGINE_SIGNATURE(55498, void(void*, uint32_t, void*, bool));                                         // SetHudCartMode
ENGINE_SIGNATURE(55568, bool());                                 // IsActivateControlsEnabled
ENGINE_SIGNATURE(55569, bool());                                 // IsJournalControlsEnabled
ENGINE_SIGNATURE(55584, void(void*, uint32_t, void*, uint32_t)); // TriggerScreenBlood
// Apply tail-calls Trigger (18570), returning the new instance.
ENGINE_SIGNATURE(55936, ImageSpaceModifierInstanceForm*(void*, uint32_t, TESForm*, float));
ENGINE_SIGNATURE(55937, void(void*, uint32_t, TESForm*, float)); // ApplyCrossFade
ENGINE_SIGNATURE(55939, void(void*, uint32_t, TESForm*));        // Remove
ENGINE_SIGNATURE(55949, void(void*, uint32_t, void*, float));    // RemoveCrossFade

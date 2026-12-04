#pragma once

#include <Forms/TESForm.h>
#include <Primitives.h>
#include <Misc/BSString.h>

// CommonLibSSE-NG SCRIPT_REFERENCED_OBJECT and Script.
struct ScriptReference
{
    BSString editorId;
    TESForm* form;
    uint32_t variableId;
    uint32_t pad1C;
};
static_assert(offsetof(ScriptReference, form) == 0x10 && sizeof(ScriptReference) == 0x20);

struct ScriptFunction
{
    const char* functionName;    // 00
    const char* shortName;       // 08
    uint32_t output;             // 10
    uint32_t pad14;              // 14
    const char* helpString;      // 18
    uint16_t referenceFunction;  // 20
    uint16_t paramCount;         // 22
    uint32_t pad24;              // 24
    void* params;                // 28
    void* executeFunction;       // 30
    void* compileFunction;       // 38
    void* conditionFunction;     // 40
    uint8_t editorFilter;        // 48
    uint8_t invalidatesCellList; // 49
    uint8_t pad4A[6];            // 4A
};
static_assert(offsetof(ScriptFunction, functionName) == 0x00);
static_assert(offsetof(ScriptFunction, referenceFunction) == 0x20);
static_assert(offsetof(ScriptFunction, executeFunction) == 0x30);
static_assert(offsetof(ScriptFunction, conditionFunction) == 0x40);
static_assert(sizeof(ScriptFunction) == 0x50);

struct Script
{
    static ScriptFunction* LookupFunction(uint32_t aOpcode) noexcept;

    uint8_t pad0[0x24];
    uint32_t referenceCount; // 24, SCRIPT_HEADER::refObjectCount
    uint32_t dataSize;       // 28, SCRIPT_HEADER::dataSize
    uint8_t pad2C[0xC];
    const char* text; // 38
    const uint8_t* data; // 40, compiled bytecode
    uint8_t pad48[0x18];
    GameList<ScriptReference> references; // 60
};
static_assert(offsetof(Script, referenceCount) == 0x24);
static_assert(offsetof(Script, dataSize) == 0x28);
static_assert(offsetof(Script, text) == 0x38);
static_assert(offsetof(Script, data) == 0x40);
static_assert(offsetof(Script, references) == 0x60);

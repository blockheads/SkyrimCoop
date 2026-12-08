#pragma once
struct hkbCharacter;
struct ahkpWorld;
struct CharacterContext;

struct hkEventContext
{
    hkEventContext(hkbCharacter* apCharacter, ahkpWorld* apWorld);

    hkbCharacter* character;
    struct hkbBehaviorGraph* behaviorGraph{nullptr};
    void* unk10{nullptr};
    CharacterContext* characterContext{nullptr};
    void* unk20{nullptr};
    void* unk28{nullptr};
    uint8_t byte30{0};
    uint8_t pad31[0x38 - 0x31];
    ahkpWorld* hkpWorld;
    void* unk40{nullptr};
    void* unk48{nullptr};
};

static_assert(offsetof(hkEventContext, character) == 0);
static_assert(offsetof(hkEventContext, hkpWorld) == 0x38);
static_assert(offsetof(hkEventContext, byte30) == 0x30);
static_assert(offsetof(hkEventContext, unk48) == 0x48);
static_assert(sizeof(hkEventContext) == 0x50);

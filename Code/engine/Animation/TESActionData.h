#pragma once

#include <Animation/BGSActionData.h>
#include <NoCopyMove.h>

struct TESObjectREFR;
struct TESIdleForm;
struct Actor;
struct BGSAction;

struct TESActionData final : BGSActionData
{
    TESActionData(uint32_t aParam1, Actor* apActor, BGSAction* apAction, TESObjectREFR* apTarget); // pass 2 for aParam1
    ~TESActionData() override;
    NO_COPY_MOVE(TESActionData);
};

static_assert(offsetof(TESActionData, eventName) == 0x28);
static_assert(offsetof(TESActionData, idleForm) == 0x48);

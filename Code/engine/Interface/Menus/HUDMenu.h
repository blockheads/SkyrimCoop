#pragma once

#include <Events.h>
#include <Interface/FxDelegateArgs.h>
#include <Interface/IMenu.h>
#include <Primitives.h>

struct UserEventEnabledEvent;
struct BSRemoteGamepadEvent;

struct HUDObject
{
    const void* vtable;
    GFxMovie* view;
    GFxValue root;
};
static_assert(sizeof(HUDObject) == 0x28);

// 51610 constructs the meter. 51672 can leave the old handle in an inactive meter.
struct EnemyHealth : HUDObject
{
    uint32_t handle;
    uint8_t pad2C[8];
    uint32_t mode;
};
static_assert(offsetof(EnemyHealth, handle) == 0x28);
static_assert(offsetof(EnemyHealth, mode) == 0x34);

struct HUDMenu : IMenu, BSTEventSink<UserEventEnabledEvent>, BSTEventSink<BSRemoteGamepadEvent>
{
    GameArray<HUDObject*> objects;
};
static_assert(offsetof(HUDMenu, objects) == 0x40);
static_assert(offsetof(HUDMenu, objects) + offsetof(GameArray<HUDObject*>, length) == 0x50);

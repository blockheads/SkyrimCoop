#pragma once

// The tasklet threads' owner (its constructor is called from 69554): its six thread handles.
struct BSTaskletManager
{
    char pad0[0x30];
    void* threadHandles[6];
};
static_assert(sizeof(BSTaskletManager) == 0x60);

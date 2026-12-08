#pragma once

struct PlayerComponent
{
    explicit PlayerComponent(uint32_t aId)
        : Id(aId)
    {
    }

    uint32_t Id;
};

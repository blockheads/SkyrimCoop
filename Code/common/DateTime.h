#pragma once

#include <cstdint>
#include <encoding/Structs/TimeModel.h>

struct DateTime
{
    [[nodiscard]] static uint32_t GetNumberOfDaysByMonthIndex(uint32_t aIndex);

    DateTime() = default;
    explicit DateTime(TimeModel aTimeModel)
        : m_timeModel(aTimeModel)
    {}

    void Update(uint64_t aDeltaTick);
    [[nodiscard]] float GetDeltaTime(uint64_t aDeltaTick) const noexcept;

    TimeModel m_timeModel;
};

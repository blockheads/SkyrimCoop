#pragma once

#include <cstdint>
#include <utility>

// 16059 skips SendRemovedToNowhereEvents (16065) at 0x14023094f for untouched base-container items.
// Read owner and item form IDs before the engine call (a temporary form can be released during it),
// then report a positive removal with no destination after the call returns.
template <class Owner, class Item, class Target, class Call, class Report>
auto RunItemRemoval(const Owner* apOwner, const Item* apItem, int32_t aCount, const Target* apTo, Call&& aCall,
                    Report&& aReport)
{
    const uint32_t ownerForm = !apTo && apOwner && apItem && aCount > 0 ? apOwner->formID : 0;
    const uint32_t itemForm = ownerForm ? apItem->formID : 0;
    const auto result = std::forward<Call>(aCall)();
    if (ownerForm && itemForm)
        std::forward<Report>(aReport)(ownerForm, itemForm);
    return result;
}

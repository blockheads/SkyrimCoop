#pragma once

#include <cstdint>
#include <utility>

// 16059 skips SendRemovedToNowhereEvents (16065) for untouched base-container items, so report such a removal here.
// The form IDs are read first: the call can release a temporary form.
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

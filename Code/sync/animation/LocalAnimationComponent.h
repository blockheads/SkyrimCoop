#pragma once

#include <Values/ActionEvent.h>
#include <optional>
#include <vector>

struct LocalAnimationComponent
{
    std::vector<ActionEvent> Actions;
    ActionEvent LastProcessedAction;

    [[nodiscard]] std::optional<ActionEvent> GetLatestAction() const noexcept
    {
        if (Actions.empty())
            return std::nullopt;
        return Actions.back();
    }

    void Append(const ActionEvent& acEvent) noexcept { Actions.push_back(acEvent); }
};

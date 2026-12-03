#pragma once

#include "elevator/model/elevator.hpp"
#include <optional>
#include <vector>

namespace elevator {
class Dispatcher {
public:
    // Координатор передаёт только свободные кабины. Равенство решает меньший ID.
    [[nodiscard]] static std::optional<int> selectNearest(
        int origin, const std::vector<Elevator>& available);
};
} // namespace elevator

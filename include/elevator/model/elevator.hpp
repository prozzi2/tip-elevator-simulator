#pragma once

#include "elevator/model/request.hpp"
#include <cstddef>
#include <optional>
#include <vector>

namespace elevator {
enum class Direction { Idle, Up, Down };
enum class ElevatorState { Idle, Moving, DoorsOpen };

class Elevator {
public:
    Elevator(int id, int capacity);
    [[nodiscard]] int id() const noexcept;
    [[nodiscard]] int floor() const noexcept;
    [[nodiscard]] int capacity() const noexcept;
    [[nodiscard]] ElevatorState state() const noexcept;
    [[nodiscard]] Direction direction() const noexcept;
    [[nodiscard]] std::size_t passengerCount() const noexcept;

private:
    friend class Simulation;
    // Вызывается рабочим потоком кабины один раз за такт.
    void advance() noexcept;
    int id_;
    int floor_ = 1;
    int capacity_;
    ElevatorState state_ = ElevatorState::Idle;
    Direction direction_ = Direction::Idle;
    int remaining_travel_ = 0;
    Tick doors_until_ = 0;
    std::optional<RequestId> pickup_;
    std::vector<RequestId> passengers_;
};
} // namespace elevator

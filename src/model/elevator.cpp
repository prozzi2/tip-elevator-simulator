#include "elevator/model/elevator.hpp"

namespace elevator {
Elevator::Elevator(int id, int capacity) : id_(id), capacity_(capacity) {}
int Elevator::id() const noexcept { return id_; }
int Elevator::floor() const noexcept { return floor_; }
int Elevator::capacity() const noexcept { return capacity_; }
ElevatorState Elevator::state() const noexcept { return state_; }
Direction Elevator::direction() const noexcept { return direction_; }
std::size_t Elevator::passengerCount() const noexcept { return passengers_.size(); }
void Elevator::advance() noexcept {
    if (state_ != ElevatorState::Moving) return;
    if (--remaining_travel_ == 0) {
        floor_ += direction_ == Direction::Up ? 1 : -1;
        state_ = ElevatorState::Idle; // Координатор решит: остановка или следующий этаж.
    }
}
} // namespace elevator

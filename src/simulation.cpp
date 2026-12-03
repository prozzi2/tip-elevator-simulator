#include "elevator/simulation.hpp"
#include "elevator/dispatch/dispatcher.hpp"
#include <algorithm>
#include <stdexcept>
#include <string>
#include <limits>

namespace elevator {
namespace {
void validate(int value, int minimum, int maximum, const char* name) {
    if (value < minimum || value > maximum) {
        throw std::invalid_argument(std::string(name) + ": допустимо " +
            std::to_string(minimum) + ".." + std::to_string(maximum));
    }
}
Direction directionTo(int from, int to) { return to > from ? Direction::Up : Direction::Down; }
}
Simulation::Simulation(Config config) : config_(config) {
    validate(config.floors, 2, 30, "Этажи");
    validate(config.elevators, 2, 8, "Лифты");
    validate(config.capacity, 1, 20, "Вместимость");
    validate(config.travel_ticks, 1, 60, "Время движения");
    validate(config.door_ticks, 1, 60, "Время остановки");
    elevators_.reserve(static_cast<std::size_t>(config.elevators));
    workers_.reserve(static_cast<std::size_t>(config.elevators));
    for (int id = 1; id <= config.elevators; ++id) elevators_.emplace_back(id, config.capacity);
    try {
        for (std::size_t i = 0; i < elevators_.size(); ++i) workers_.emplace_back(&Simulation::worker, this, i);
    } catch (...) {
        { std::lock_guard<std::mutex> lock(state_); shutdown_ = true; }
        work_ready_.notify_all();
        for (auto& thread : workers_) thread.join();
        throw;
    }
}
Simulation::~Simulation() { stop(); }
void Simulation::worker(std::size_t index) {
    Tick seen = 0;
    std::unique_lock<std::mutex> lock(state_);
    for (;;) {
        work_ready_.wait(lock, [&] { return shutdown_ || generation_ != seen; });
        if (shutdown_) return;
        elevators_[index].advance();
        seen = generation_;
        if (++completed_workers_ == elevators_.size()) work_done_.notify_one();
    }
}
RequestId Simulation::addRequest(int origin, int destination) {
    std::lock_guard<std::mutex> command(command_);
    std::lock_guard<std::mutex> lock(state_);
    if (stopped_) throw std::logic_error("Модель остановлена; создайте новый запуск");
    validate(origin, 1, config_.floors, "Отправление");
    validate(destination, 1, config_.floors, "Назначение");
    if (origin == destination) throw std::invalid_argument("Этажи отправления и назначения совпадают");
    return addRequestUnlocked(origin, destination);
}
RequestId Simulation::addRequestUnlocked(int origin, int destination) {
    const auto id = static_cast<RequestId>(requests_.size());
    requests_.push_back({id, origin, destination, tick_, {}, {}, {}, RequestStatus::Waiting});
    events_.push_back({tick_, EventType::Created, {}, id, origin});
    return id;
}
void Simulation::setScenario(std::vector<ScheduledRequest> scenario) {
    std::lock_guard<std::mutex> command(command_);
    std::lock_guard<std::mutex> lock(state_);
    if (stopped_ || tick_ != 0 || !requests_.empty() || scenario_loaded_)
        throw std::logic_error("Сценарий можно загрузить один раз в новую модель до первого такта и ручных заявок");
    for (const auto& entry : scenario) {
        validate(entry.origin, 1, config_.floors, "Отправление");
        validate(entry.destination, 1, config_.floors, "Назначение");
        if (entry.origin == entry.destination)
            throw std::invalid_argument("Этажи отправления и назначения совпадают");
    }
    std::stable_sort(scenario.begin(), scenario.end(), [](const auto& a, const auto& b) { return a.tick < b.tick; });
    scenario_ = std::move(scenario);
    scenario_loaded_ = true;
}
std::size_t Simulation::pendingScheduled() const {
    std::lock_guard<std::mutex> command(command_);
    std::lock_guard<std::mutex> lock(state_);
    return scenario_.size() - next_scheduled_;
}
SimulationSnapshot Simulation::snapshot() const {
    std::lock_guard<std::mutex> command(command_);
    std::lock_guard<std::mutex> lock(state_);
    return {config_, tick_, scenario_.size() - next_scheduled_, finishedUnlocked(), stopped_, requests_, events_};
}
bool Simulation::step() {
    std::lock_guard<std::mutex> command(command_);
    std::unique_lock<std::mutex> lock(state_);
    if (stopped_ || paused_) return false;
    if (tick_ > std::numeric_limits<Tick>::max() - static_cast<Tick>(config_.door_ticks) - 1)
        throw std::overflow_error("Достигнут предел модельного времени");
    while (next_scheduled_ < scenario_.size() && scenario_[next_scheduled_].tick == tick_) {
        const auto& entry = scenario_[next_scheduled_];
        addRequestUnlocked(entry.origin, entry.destination);
        ++next_scheduled_;
    }
    // Рабочие потоки меняют только положение своих кабин. События обрабатываются
    // координатором после барьера, поэтому порядок пробуждения не меняет результат.
    completed_workers_ = 0;
    ++generation_;
    work_ready_.notify_all();
    work_done_.wait(lock, [&] { return completed_workers_ == elevators_.size(); });
    processArrivals();
    assignWaiting();
    for (auto& cabin : elevators_) serveFloor(cabin);
    for (auto& cabin : elevators_) scheduleMovement(cabin);
    verifyInvariants();
    ++tick_;
    return true;
}
void Simulation::record(EventType type, const Elevator& cabin, std::optional<RequestId> request) {
    events_.push_back({tick_, type, cabin.id_, request, cabin.floor_});
}
void Simulation::openDoors(Elevator& cabin) {
    if (cabin.state_ != ElevatorState::DoorsOpen) {
        cabin.state_ = ElevatorState::DoorsOpen;
        cabin.doors_until_ = tick_ + static_cast<Tick>(config_.door_ticks);
        record(EventType::DoorsOpened, cabin);
    }
}
void Simulation::processArrivals() {
    for (auto& cabin : elevators_) {
        const bool doors_closed = cabin.state_ == ElevatorState::DoorsOpen && tick_ >= cabin.doors_until_;
        if (doors_closed) {
            cabin.state_ = ElevatorState::Idle;
            record(EventType::DoorsClosed, cabin);
        }
        // После advance() remaining == 0 и Idle означают прибытие на соседний этаж.
        if (cabin.state_ == ElevatorState::Idle && !doors_closed && cabin.direction_ != Direction::Idle) {
            record(EventType::Arrived, cabin);
        }
        if (cabin.state_ == ElevatorState::Moving) continue;
        auto it = cabin.passengers_.begin();
        while (it != cabin.passengers_.end()) {
            auto& request = requests_.at(static_cast<std::size_t>(*it));
            if (request.destination != cabin.floor_) { ++it; continue; }
            openDoors(cabin);
            request.status = RequestStatus::Completed;
            request.completed_at = tick_;
            record(EventType::Completed, cabin, request.id);
            it = cabin.passengers_.erase(it);
        }
        if (cabin.passengers_.empty() && !cabin.pickup_) cabin.direction_ = Direction::Idle;
    }
}
void Simulation::assignWaiting() {
    // Реестр хранится в порядке создания: обход даёт FIFO без отдельной очереди ID.
    for (auto& request : requests_) {
        if (request.status != RequestStatus::Waiting) continue;
        std::vector<Elevator> available;
        for (const auto& cabin : elevators_) {
            if (cabin.state_ == ElevatorState::Idle && !cabin.pickup_ && cabin.passengers_.empty()) {
                available.push_back(cabin);
            }
        }
        const auto selected = Dispatcher::selectNearest(request.origin, available);
        if (!selected) break;
        auto& cabin = elevators_.at(static_cast<std::size_t>(*selected - 1));
        cabin.pickup_ = request.id;
        request.status = RequestStatus::Assigned;
        request.elevator_id = cabin.id_;
        record(EventType::Assigned, cabin, request.id);
    }
}
void Simulation::board(Elevator& cabin, Request& request) {
    openDoors(cabin);
    request.status = RequestStatus::InTransit;
    request.elevator_id = cabin.id_;
    request.boarded_at = tick_;
    cabin.passengers_.push_back(request.id);
    record(EventType::Boarded, cabin, request.id);
}
void Simulation::serveFloor(Elevator& cabin) {
    if (cabin.state_ == ElevatorState::Moving) return;
    if (cabin.pickup_) {
        auto& request = requests_.at(static_cast<std::size_t>(*cabin.pickup_));
        if (request.origin == cabin.floor_) {
            cabin.direction_ = directionTo(request.origin, request.destination);
            board(cabin, request);
            cabin.pickup_.reset();
        }
    }
    if (cabin.passengers_.empty()) return;
    for (auto& request : requests_) {
        if (cabin.passengers_.size() >= static_cast<std::size_t>(cabin.capacity_)) break;
        // Попутно принимаются ожидающие неназначенные заявки своего направления.
        if (request.status == RequestStatus::Waiting && request.origin == cabin.floor_ &&
            directionTo(request.origin, request.destination) == cabin.direction_) {
            request.status = RequestStatus::Assigned;
            request.elevator_id = cabin.id_;
            record(EventType::Assigned, cabin, request.id);
            board(cabin, request);
        }
    }
}
void Simulation::scheduleMovement(Elevator& cabin) {
    if (cabin.state_ != ElevatorState::Idle) return;
    int target = cabin.floor_;
    if (cabin.pickup_) target = requests_.at(static_cast<std::size_t>(*cabin.pickup_)).origin;
    else if (!cabin.passengers_.empty()) {
        // Все пассажиры едут в одном направлении; ближайший пункт высадки — следующий.
        target = requests_.at(static_cast<std::size_t>(cabin.passengers_.front())).destination;
        for (auto id : cabin.passengers_) {
            const int destination = requests_.at(static_cast<std::size_t>(id)).destination;
            if (cabin.direction_ == Direction::Up) target = std::min(target, destination);
            else target = std::max(target, destination);
        }
    }
    if (target == cabin.floor_) { cabin.direction_ = Direction::Idle; return; }
    cabin.direction_ = directionTo(cabin.floor_, target);
    cabin.state_ = ElevatorState::Moving;
    cabin.remaining_travel_ = config_.travel_ticks;
}
void Simulation::verifyInvariants() const {
    std::vector<int> owners(requests_.size(), 0);
    for (const auto& cabin : elevators_) {
        if (cabin.floor_ < 1 || cabin.floor_ > config_.floors ||
            cabin.passengers_.size() > static_cast<std::size_t>(cabin.capacity_) ||
            (cabin.state_ == ElevatorState::Moving &&
                (cabin.direction_ == Direction::Idle || cabin.remaining_travel_ <= 0))) {
            throw std::logic_error("Нарушено состояние кабины");
        }
        if (cabin.pickup_) {
            const auto& request = requests_.at(static_cast<std::size_t>(*cabin.pickup_));
            ++owners.at(static_cast<std::size_t>(request.id));
            if (request.status != RequestStatus::Assigned || request.elevator_id != cabin.id_) {
                throw std::logic_error("Нарушено назначение заявки");
            }
        }
        for (auto id : cabin.passengers_) {
            const auto& request = requests_.at(static_cast<std::size_t>(id));
            ++owners.at(static_cast<std::size_t>(id));
            if (request.status != RequestStatus::InTransit || request.elevator_id != cabin.id_ ||
                !request.boarded_at || *request.boarded_at < request.created_at) {
                throw std::logic_error("Нарушено состояние пассажира");
            }
        }
    }
    for (const auto& request : requests_) {
        const bool active = request.status == RequestStatus::Assigned || request.status == RequestStatus::InTransit;
        if (owners.at(static_cast<std::size_t>(request.id)) != (active ? 1 : 0) ||
            (request.status == RequestStatus::Completed &&
                (!request.completed_at || !request.boarded_at || *request.completed_at < *request.boarded_at))) {
            throw std::logic_error("Заявка потеряна, продублирована или имеет неверное время");
        }
    }
}
bool Simulation::finishedUnlocked() const {
    return next_scheduled_ == scenario_.size() && std::all_of(requests_.begin(), requests_.end(), [](const auto& request) {
        return request.status == RequestStatus::Completed;
    }) && std::all_of(elevators_.begin(), elevators_.end(), [](const auto& cabin) {
        return cabin.state() == ElevatorState::Idle;
    });
}
bool Simulation::runUntilDone(Tick max_steps) {
    for (Tick i = 0; i < max_steps && !finished(); ++i) if (!step()) return false;
    return finished();
}
void Simulation::pause() {
    std::lock_guard<std::mutex> command(command_);
    std::lock_guard<std::mutex> lock(state_);
    if (!stopped_) paused_ = true;
}
void Simulation::resume() {
    std::lock_guard<std::mutex> command(command_);
    std::lock_guard<std::mutex> lock(state_);
    if (!stopped_) paused_ = false;
}
void Simulation::stop() {
    std::lock_guard<std::mutex> command(command_);
    { std::lock_guard<std::mutex> lock(state_); stopped_ = true; shutdown_ = true; }
    work_ready_.notify_all();
    for (auto& thread : workers_) if (thread.joinable()) thread.join();
}
bool Simulation::finished() const {
    std::lock_guard<std::mutex> command(command_);
    std::lock_guard<std::mutex> lock(state_);
    return finishedUnlocked();
}
bool Simulation::paused() const {
    std::lock_guard<std::mutex> command(command_);
    std::lock_guard<std::mutex> lock(state_);
    return paused_;
}
bool Simulation::stopped() const {
    std::lock_guard<std::mutex> command(command_);
    std::lock_guard<std::mutex> lock(state_);
    return stopped_;
}
Tick Simulation::nextTick() const {
    std::lock_guard<std::mutex> command(command_);
    std::lock_guard<std::mutex> lock(state_);
    return tick_;
}
std::vector<Elevator> Simulation::elevators() const {
    std::lock_guard<std::mutex> command(command_);
    std::lock_guard<std::mutex> lock(state_);
    return elevators_;
}
std::vector<Request> Simulation::requests() const {
    std::lock_guard<std::mutex> command(command_);
    std::lock_guard<std::mutex> lock(state_);
    return requests_;
}
std::vector<Event> Simulation::events() const {
    std::lock_guard<std::mutex> command(command_);
    std::lock_guard<std::mutex> lock(state_);
    return events_;
}
Metrics Simulation::metrics() const {
    std::lock_guard<std::mutex> command(command_);
    std::lock_guard<std::mutex> lock(state_);
    return Statistics::compute(requests_);
}
Config Simulation::config() const noexcept { return config_; }
} // namespace elevator

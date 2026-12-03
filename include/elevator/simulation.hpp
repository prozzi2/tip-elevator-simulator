#pragma once

#include "elevator/model/config.hpp"
#include "elevator/model/scenario.hpp"
#include "elevator/model/elevator.hpp"
#include "elevator/statistics/statistics.hpp"
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

namespace elevator {
struct SimulationSnapshot {
    Config config;
    Tick next_tick;
    std::size_t scheduled_pending;
    bool finished;
    bool stopped;
    std::vector<Request> requests;
    std::vector<Event> events;
};
class Simulation {
public:
    explicit Simulation(Config config = {});
    ~Simulation();
    Simulation(const Simulation&) = delete;
    Simulation& operator=(const Simulation&) = delete;

    RequestId addRequest(int origin, int destination);
    // Сценарий загружается один раз до первого такта и до ручных заявок.
    void setScenario(std::vector<ScheduledRequest> scenario);
    [[nodiscard]] std::size_t pendingScheduled() const;
    [[nodiscard]] SimulationSnapshot snapshot() const;
    // Обрабатывает следующий такт. false — пауза либо окончательная остановка.
    bool step();
    // Ограниченный запуск: false — лимит, пауза или остановка до завершения заявок.
    bool runUntilDone(Tick max_steps = 100000);
    void pause();
    void resume();
    void stop();
    [[nodiscard]] bool finished() const;
    [[nodiscard]] bool paused() const;
    [[nodiscard]] bool stopped() const;
    [[nodiscard]] Tick nextTick() const;
    [[nodiscard]] Config config() const noexcept;
    // Возвращаются копии, чтобы снаружи нельзя было изменить данные рабочих потоков.
    [[nodiscard]] std::vector<Elevator> elevators() const;
    [[nodiscard]] std::vector<Request> requests() const;
    [[nodiscard]] std::vector<Event> events() const;
    [[nodiscard]] Metrics metrics() const;

private:
    RequestId addRequestUnlocked(int origin, int destination);
    void worker(std::size_t index);
    void processArrivals();
    void assignWaiting();
    void serveFloor(Elevator& cabin);
    void openDoors(Elevator& cabin);
    void board(Elevator& cabin, Request& request);
    void scheduleMovement(Elevator& cabin);
    void verifyInvariants() const;
    bool finishedUnlocked() const;
    void record(EventType type, const Elevator& cabin, std::optional<RequestId> request = {});

    Config config_;
    // Все команды применяются на границе тактов. Порядок блокировок: command_, state_.
    mutable std::mutex command_;
    mutable std::mutex state_;
    std::condition_variable work_ready_, work_done_;
    std::vector<Elevator> elevators_;
    std::vector<Request> requests_;
    std::vector<ScheduledRequest> scenario_;
    std::size_t next_scheduled_ = 0;
    bool scenario_loaded_ = false;
    std::vector<Event> events_;
    std::vector<std::thread> workers_;
    Tick tick_ = 0;
    Tick generation_ = 0;
    std::size_t completed_workers_ = 0;
    bool paused_ = false;
    bool stopped_ = false;
    bool shutdown_ = false;
};
} // namespace elevator

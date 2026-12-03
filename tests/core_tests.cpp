#include "elevator/simulation.hpp"
#include "elevator/io/console.hpp"
#include <cmath>
#include <functional>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace elevator;
namespace {
void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}
template<class Exception, class Function> void rejects(Function action) {
    try { action(); } catch (const Exception&) { return; }
    throw std::runtime_error("Expected exception was not thrown");
}
void initial() {
    Simulation model;
    require(model.elevators().size() == 2 && model.nextTick() == 0, "Initial state");
    require(model.finished(), "Empty simulation is finished");
    const auto metrics = model.metrics();
    require(!metrics.average_wait && !metrics.maximum_wait && !metrics.average_ride, "No invented zero averages");
}
void config() {
    for (int field = 0; field != 5; ++field) {
        for (bool above : {false, true}) {
            Config config;
            int* values[] = {&config.floors, &config.elevators, &config.capacity, &config.travel_ticks, &config.door_ticks};
            const int limits[] = {31, 9, 21, 61, 61};
            *values[field] = above ? limits[field] : 0;
            rejects<std::invalid_argument>([&] { Simulation invalid(config); });
        }
    }
    Simulation minimum({2, 2, 1, 1, 1});
    Simulation maximum({30, 8, 20, 60, 60});
}
void invalidRequest() {
    Simulation model;
    for (const auto& pair : std::vector<std::pair<int, int>>{{0,2},{1,11},{2,2},{-1,3}})
        rejects<std::invalid_argument>([&] { model.addRequest(pair.first, pair.second); });
    require(model.requests().empty() && model.events().empty(), "Invalid input changed model");
    require(model.addRequest(1,3) == 0, "Invalid input consumed ID");
}
void trip() {
    Simulation model;
    model.addRequest(1,3);
    require(model.step(), "Step 0");
    auto cabins = model.elevators();
    require(cabins[0].state() == ElevatorState::DoorsOpen && cabins[0].floor() == 1, "Board before motion");
    require(model.requests()[0].boarded_at == 0, "Board at tick 0");
    model.step(); // 1: close, start moving
    require(model.elevators()[0].floor() == 1, "No instant movement on close");
    model.step(); // 2: floor 2
    require(model.elevators()[0].floor() == 2, "One floor per tick");
    model.step(); // 3: floor 3, unload
    const auto request = model.requests()[0];
    require(request.completed_at == 3 && request.elevator_id == 1, "SRS AT-02 time or tie break");
    require(model.metrics().average_wait == 0 && model.metrics().average_ride == 3, "AT-02 metrics");
    require(!model.finished(), "Doors still open");
    require(model.runUntilDone() && model.finished(), "Close final doors");
}
void timing() {
    Simulation model({10, 2, 4, 2, 3});
    model.addRequest(1,3);
    require(model.runUntilDone(), "Timed journey completes");
    require(model.requests()[0].completed_at == 7, "Door + travel timing");
    int arrivals = 0, opened = 0, closed = 0;
    for (const auto& event : model.events()) {
        if (event.elevator_id != 1) continue;
        if (event.type == EventType::Arrived) ++arrivals;
        if (event.type == EventType::DoorsOpened) ++opened;
        if (event.type == EventType::DoorsClosed) ++closed;
    }
    require(arrivals == 2 && opened == 2 && closed == 2, "Duplicate arrival on door close");
}
void simultaneous() {
    Simulation model({10,2,1,1,1});
    model.addRequest(1,10); model.addRequest(1,9); model.addRequest(1,8);
    model.step();
    const auto requests = model.requests();
    require(requests[0].elevator_id == 1 && requests[1].elevator_id == 2, "Distinct assignments");
    require(requests[2].status == RequestStatus::Waiting, "Third request must wait");
    require(model.runUntilDone() && model.metrics().completed == 3, "Queued request lost");
}
void capacity() {
    Simulation model({10,2,1,1,1});
    for (int i = 0; i < 12; ++i) model.addRequest(1,10);
    for (int i = 0; i < 1000 && !model.finished(); ++i) {
        require(model.step(), "Step capacity scenario");
        for (const auto& cabin : model.elevators()) require(cabin.passengerCount() <= 1, "Cabin overloaded");
    }
    require(model.finished() && model.metrics().completed == 12, "Capacity scenario stuck");
}
void pickup() {
    Simulation model;
    model.addRequest(1,8); // cabin 1 travels upward
    model.addRequest(10,1); // cabin 2 busy approaching floor 10
    model.step(); model.step();
    const auto along = model.addRequest(2,5);
    const auto opposite = model.addRequest(2,1);
    model.step(); // tick 2: cabin 1 arrives floor 2
    auto requests = model.requests();
    require(requests[along].boarded_at == 2 && requests[along].elevator_id == 1, "Missed pickup along route");
    require(requests[opposite].status == RequestStatus::Waiting, "Boarded opposite direction");
    require(model.runUntilDone() && model.metrics().completed == 4, "Pickup scenario unfinished");
}
void nearest() {
    Simulation model;
    model.addRequest(1,8); model.addRequest(1,4);
    require(model.runUntilDone(), "Position cabins");
    const auto id = model.addRequest(5,6);
    model.step();
    require(model.requests()[id].elevator_id == 2, "Nearest cabin is 2");
    Simulation tied;
    tied.addRequest(1,3); tied.addRequest(1,7); tied.runUntilDone();
    const auto tie = tied.addRequest(5,6); tied.step();
    require(tied.requests()[tie].elevator_id == 1, "Distance tie uses smaller ID");
}
void pause() {
    Simulation model;
    model.addRequest(1,10); model.step(); model.step();
    const auto tick = model.nextTick(); const auto count = model.events().size();
    model.pause();
    require(model.paused() && !model.step() && !model.runUntilDone(3), "Paused model advanced");
    require(model.nextTick() == tick && model.events().size() == count, "Pause changed time or events");
    model.resume();
    require(model.runUntilDone(), "Cannot resume journey");
}
void stop() {
    for (int stage : {0,1,2,3}) {
        Simulation model;
        model.addRequest(1,10);
        if (stage > 0) model.step(); // doors
        if (stage > 1) model.step(); // moving
        if (stage == 3) model.pause();
        const auto tick = model.nextTick();
        model.stop(); model.stop(); model.resume();
        require(model.stopped() && !model.step() && model.nextTick() == tick, "Stopped model advanced");
        require(model.metrics().unfinished == 1, "Lost unfinished request");
        rejects<std::logic_error>([&] { model.addRequest(1,2); });
    }
}
std::vector<Event> scenario() {
    Simulation model({10,4,3,2,2});
    for (int i = 0; i < 30; ++i) {
        int from = i % 10 + 1; int to = (i * 7 + 3) % 10 + 1;
        if (from == to) to = from % 10 + 1;
        model.addRequest(from,to);
    }
    require(model.runUntilDone(), "Determinism scenario unfinished");
    return model.events();
}
void repeatable() {
    const auto first = scenario();
    for (int run = 0; run < 3; ++run) {
        const auto second = scenario();
        require(first.size() == second.size(), "Different event count");
        for (std::size_t i = 0; i < first.size(); ++i) {
            const auto& a = first[i]; const auto& b = second[i];
            require(a.tick == b.tick && a.type == b.type && a.elevator_id == b.elevator_id &&
                a.request_id == b.request_id && a.floor == b.floor, "Thread schedule changed event order");
        }
    }
}
void load() {
    Simulation model({30,8,4,1,1});
    for (int i = 0; i < 1000; ++i) {
        int from = i % 30 + 1; int to = (i * 13 + 4) % 30 + 1;
        if (from == to) to = from % 30 + 1;
        model.addRequest(from,to);
    }
    for (int i = 0; i < 10000; ++i) require(model.step(), "Load step blocked");
    const auto metrics = model.metrics();
    require(metrics.created == metrics.completed + metrics.unfinished && metrics.created == 1000, "Conservation of requests");
    require(model.runUntilDone() && model.metrics().completed == 1000, "Lost requests under load");
    std::vector<int> boarded(1000), completed(1000);
    for (const auto& event : model.events()) {
        if (event.type == EventType::Boarded) ++boarded.at(*event.request_id);
        if (event.type == EventType::Completed) ++completed.at(*event.request_id);
    }
    for (int i = 0; i < 1000; ++i) require(boarded[i] == 1 && completed[i] == 1, "Duplicated or missing service");
}
void console() {
    Simulation model;
    std::istringstream input("bad\nadd 0 3\nadd 1 3\npause\nstep\nresume\nstep x\nrun\nreport\nstop\n");
    std::ostringstream output;
    runConsole(model,input,output);
    require(model.stopped() && model.metrics().completed == 1, "Console did not recover from input errors");
    require(output.str().find("Ошибка") != std::string::npos, "Errors not reported");
    Simulation eof;
    std::istringstream empty;
    runConsole(eof,empty,output);
    require(eof.stopped(), "EOF did not join threads");
}
}
int main(int argc, char** argv) {
    const std::vector<std::pair<std::string,std::function<void()>>> tests = {
        {"initial",initial},{"config",config},{"invalid_request",invalidRequest},{"trip",trip},
        {"timing",timing},{"simultaneous",simultaneous},{"capacity",capacity},{"pickup",pickup},
        {"nearest",nearest},{"pause",pause},{"stop",stop},{"repeatable",repeatable},{"load",load},{"console",console}
    };
    try {
        if (argc != 2) throw std::runtime_error("Expected test case name");
        for (const auto& test : tests) if (test.first == argv[1]) {
            test.second(); std::cout << "PASS " << test.first << '\n'; return 0;
        }
        throw std::runtime_error("Unknown test case");
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n'; return 1;
    }
}

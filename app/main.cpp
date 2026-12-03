#include "elevator/io/console.hpp"
#include "elevator/io/csv.hpp"
#include <charconv>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
template<class T> T integer(const std::string& value, const std::string& option) {
    T result{};
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result);
    if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size())
        throw std::invalid_argument("Ожидалось целое число после " + option);
    return result;
}
}
int main(int argc, char** argv) {
    try {
        elevator::Config config;
        bool interactive = false;
        std::filesystem::path scenario_path, output_path;
        elevator::Tick max_steps = 100000;
        for (int i = 1; i < argc; ++i) {
            const std::string option = argv[i];
            if (option == "--help") {
                std::cout << "Симулятор лифтов, C++17, вариант 15\n"
                          << "Без аргументов: демонстрация трёх поездок.\n"
                          << "--interactive: пошаговая консоль\n"
                          << "--scenario FILE: загрузить CSV-сценарий\n"
                          << "--output DIR: сохранить журнал, заявки и отчёт\n"
                          << "--max-steps N: лимит автоматического запуска, по умолчанию 100000\n"
                          << "--floors N --elevators N --capacity N --travel-ticks N --door-ticks N\n";
                return 0;
            }
            if (option == "--interactive") { interactive = true; continue; }
            if (option != "--floors" && option != "--elevators" && option != "--capacity" &&
                option != "--travel-ticks" && option != "--door-ticks" && option != "--scenario" &&
                option != "--output" && option != "--max-steps")
                throw std::invalid_argument("Неизвестный аргумент: " + option);
            if (++i >= argc) throw std::invalid_argument("Отсутствует значение " + option);
            const std::string value = argv[i];
            if (value.empty()) throw std::invalid_argument("Пустое значение " + option);
            if (option == "--scenario") scenario_path = value;
            else if (option == "--output") output_path = value;
            else if (option == "--max-steps") {
                max_steps = integer<elevator::Tick>(value,option);
                if (max_steps == 0) throw std::invalid_argument("--max-steps должен быть положительным");
            } else {
                const auto number = integer<int>(value,option);
                if (option == "--floors") config.floors = number;
                else if (option == "--elevators") config.elevators = number;
                else if (option == "--capacity") config.capacity = number;
                else if (option == "--travel-ticks") config.travel_ticks = number;
                else config.door_ticks = number;
            }
        }
        // Файл проверяется целиком до создания модели и первого шага.
        std::vector<elevator::ScheduledRequest> scenario;
        if (!scenario_path.empty()) scenario = elevator::readScenarioFile(scenario_path,config.floors);
        elevator::Simulation simulation(config);
        if (!scenario_path.empty()) simulation.setScenario(std::move(scenario));
        std::cout << "Симулятор лифтов — вариант 15\n";
        bool complete = true;
        if (interactive) scenario_path = elevator::runConsole(simulation,std::cin,std::cout,scenario_path);
        else {
            if (scenario_path.empty()) {
                simulation.addRequest(1,config.floors);
                simulation.addRequest(config.floors,1);
                simulation.addRequest(1,2);
            }
            complete = simulation.runUntilDone(max_steps);
            elevator::printEvents(simulation,std::cout);
            elevator::printStatus(simulation,std::cout);
            simulation.stop();
            elevator::printMetrics(simulation,std::cout);
        }
        if (!output_path.empty()) {
            elevator::exportResults(simulation.snapshot(),output_path,scenario_path);
            std::cout << "Результаты сохранены: " << output_path.string() << '\n';
        }
        if (!complete) {
            std::cerr << "Достигнут лимит тактов; запуск не завершён. Увеличьте --max-steps.\n";
            return 2;
        }
    } catch (const std::exception& error) {
        std::cerr << "Ошибка: " << error.what() << '\n';
        return 1;
    }
}

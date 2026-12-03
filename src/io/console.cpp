#include "elevator/io/console.hpp"
#include "elevator/io/csv.hpp"
#include <iomanip>
#include <charconv>
#include <istream>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace elevator {
namespace {
int number(const std::string& text) {
    int value = 0;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size())
        throw std::invalid_argument("Ожидалось целое число");
    return value;
}
const char* name(ElevatorState state) {
    switch (state) {
        case ElevatorState::Idle: return "стоит";
        case ElevatorState::Moving: return "движется";
        case ElevatorState::DoorsOpen: return "двери открыты";
    }
    return "?";
}
const char* name(RequestStatus status) {
    switch (status) {
        case RequestStatus::Waiting: return "ожидание";
        case RequestStatus::Assigned: return "назначена";
        case RequestStatus::InTransit: return "в поездке";
        case RequestStatus::Completed: return "завершена";
    }
    return "?";
}
const char* name(EventType type) {
    switch (type) {
        case EventType::Created: return "создана";
        case EventType::Assigned: return "назначена";
        case EventType::Arrived: return "прибыл на этаж";
        case EventType::DoorsOpened: return "двери открыты";
        case EventType::DoorsClosed: return "двери закрыты";
        case EventType::Boarded: return "посадка";
        case EventType::Completed: return "высадка";
    }
    return "?";
}
void help(std::ostream& output) {
    output << "add FROM TO  — добавить пассажира, например add 1 7\n"
           << "load FILE    — загрузить CSV до первого такта и ручных заявок\n"
           << "save DIR     — сохранить events.csv, requests.csv и report.csv\n"
           << "step [N]     — выполнить 1 или N тактов (1..100000)\n"
           << "run [N]      — до завершения, максимум N тактов (по умолчанию 100000)\n"
           << "status       — кабины и заявки\n"
           << "log          — журнал событий\n"
           << "report       — статистика\n"
           << "pause/resume — запретить/разрешить изменение модельного времени\n"
           << "stop/quit    — завершить потоки и вывести отчёт\n"
           << "help         — эта справка\n"
           << "Модель пошаговая: между командами время не идёт. run выполняется до возврата приглашения.\n";
}
}
void printStatus(const Simulation& simulation, std::ostream& output) {
    output << "Следующий такт: " << simulation.nextTick()
           << (simulation.stopped() ? " [остановлена]" : simulation.paused() ? " [пауза]" : "") << '\n';
    output << "Будущих вызовов в сценарии: " << simulation.pendingScheduled() << '\n';
    for (const auto& cabin : simulation.elevators()) {
        output << "Лифт " << cabin.id() << ": этаж " << cabin.floor() << ", " << name(cabin.state())
               << ", направление " << (cabin.direction() == Direction::Up ? "вверх" :
                   cabin.direction() == Direction::Down ? "вниз" : "нет")
               << ", пассажиров " << cabin.passengerCount() << '/' << cabin.capacity() << '\n';
    }
    for (const auto& request : simulation.requests()) {
        output << "Заявка " << request.id << ": " << request.origin << " -> " << request.destination
               << ", " << name(request.status);
        if (request.elevator_id) output << ", лифт " << *request.elevator_id;
        output << '\n';
    }
}
void printEvents(const Simulation& simulation, std::ostream& output) {
    for (const auto& event : simulation.events()) {
        output << "Такт " << event.tick << ": " << name(event.type) << ", этаж " << event.floor;
        if (event.elevator_id) output << ", лифт " << *event.elevator_id;
        if (event.request_id) output << ", заявка " << *event.request_id;
        output << '\n';
    }
}
void printMetrics(const Simulation& simulation, std::ostream& output) {
    const auto metrics = simulation.metrics();
    output << "Создано: " << metrics.created << ", завершено: " << metrics.completed
           << ", незавершено: " << metrics.unfinished << '\n';
    output << "Будущих вызовов в сценарии: " << simulation.pendingScheduled() << '\n';
    output << "Среднее ожидание: ";
    if (metrics.average_wait) output << *metrics.average_wait; else output << "нет данных";
    output << "; максимальное: ";
    if (metrics.maximum_wait) output << *metrics.maximum_wait; else output << "нет данных";
    output << "; средняя поездка: ";
    if (metrics.average_ride) output << *metrics.average_ride; else output << "нет данных";
    output << " (тактов)\n";
}
std::filesystem::path runConsole(Simulation& simulation, std::istream& input, std::ostream& output,
                                std::filesystem::path scenario_path) {
    help(output);
    std::string line;
    while (!simulation.stopped() && (output << "> " << std::flush) && std::getline(input, line)) {
        std::istringstream parser(line);
        std::vector<std::string> words;
        bool valid_tokens = true;
        while (parser >> std::ws && !parser.eof()) {
            std::string word;
            if (!(parser >> std::quoted(word))) { valid_tokens = false; break; }
            words.push_back(word);
        }
        if (!valid_tokens) { output << "Ошибка: незакрытые кавычки\n"; continue; }
        if (words.empty()) continue;
        try {
            const auto& command = words[0];
            if (command == "load") {
                if (words.size() != 2 || words[1].empty()) throw std::invalid_argument("Формат: load FILE");
                auto scenario = readScenarioFile(words[1],simulation.config().floors);
                const auto count = scenario.size();
                simulation.setScenario(std::move(scenario));
                scenario_path = words[1];
                output << "Сценарий загружен: " << count << " вызовов\n";
            } else if (command == "save") {
                if (words.size() != 2 || words[1].empty()) throw std::invalid_argument("Формат: save DIR");
                exportResults(simulation.snapshot(),words[1],scenario_path);
                output << "Результаты сохранены: " << words[1] << '\n';
            } else if (command == "add") {
                if (words.size() != 3) throw std::invalid_argument("Формат: add FROM TO");
                const auto id = simulation.addRequest(number(words[1]), number(words[2]));
                output << "Создана заявка " << id << '\n';
            } else if (command == "step" || command == "run") {
                if (words.size() > 2) throw std::invalid_argument("У команды только один параметр N");
                const int count = words.size() == 2 ? number(words[1]) : command == "step" ? 1 : 100000;
                if (count < 1 || count > 100000) throw std::invalid_argument("N: допустимо 1..100000");
                if (command == "run") {
                    output << (simulation.runUntilDone(static_cast<Tick>(count)) ?
                        "Все заявки завершены\n" : "Запуск прерван паузой или достигнут лимит тактов\n");
                } else {
                    for (int i = 0; i < count && simulation.step(); ++i) {}
                }
                printStatus(simulation, output);
            } else {
                if (words.size() != 1) throw std::invalid_argument("Лишние параметры команды");
                if (command == "help") help(output);
                else if (command == "status") printStatus(simulation, output);
                else if (command == "log") printEvents(simulation, output);
                else if (command == "report") printMetrics(simulation, output);
                else if (command == "pause") { simulation.pause(); output << "Пауза\n"; }
                else if (command == "resume") { simulation.resume(); output << "Модель продолжена\n"; }
                else if (command == "stop" || command == "quit") simulation.stop();
                else throw std::invalid_argument("Неизвестная команда; введите help");
            }
        } catch (const ExportError&) {
            simulation.stop();
            throw; // Неполный экспорт — ошибка запуска, а не обычная ошибка ввода.
        } catch (const std::exception& error) { output << "Ошибка: " << error.what() << '\n'; }
    }
    simulation.stop(); // EOF тоже завершает все рабочие потоки.
    printMetrics(simulation, output);
    return scenario_path;
}
} // namespace elevator

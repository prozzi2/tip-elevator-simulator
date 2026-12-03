#include "elevator/io/csv.hpp"
#include <array>
#include <charconv>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>

namespace elevator {
namespace {
std::string trim(const std::string& text) {
    const auto first = text.find_first_not_of(" \t\r");
    if (first == std::string::npos) return {};
    return text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
}
std::runtime_error lineError(std::size_t line, const std::string& message) {
    return std::runtime_error("Строка " + std::to_string(line) + ": " + message);
}
std::array<std::string,3> fields(const std::string& line, std::size_t number) {
    const auto first = line.find(',');
    const auto second = first == std::string::npos ? first : line.find(',', first + 1);
    if (first == std::string::npos || second == std::string::npos || line.find(',', second + 1) != std::string::npos)
        throw lineError(number, "ожидаются ровно 3 поля через запятую");
    return {trim(line.substr(0, first)), trim(line.substr(first + 1, second - first - 1)), trim(line.substr(second + 1))};
}
template<class Number> Number integer(const std::string& text, std::size_t line, const char* name) {
    Number result{};
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), result);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size())
        throw lineError(line, std::string(name) + ": требуется целое число в допустимом диапазоне");
    return result;
}
const char* eventName(EventType type) {
    switch (type) {
        case EventType::Created: return "created";
        case EventType::Assigned: return "assigned";
        case EventType::Arrived: return "arrived";
        case EventType::DoorsOpened: return "doors_opened";
        case EventType::DoorsClosed: return "doors_closed";
        case EventType::Boarded: return "boarded";
        case EventType::Completed: return "completed";
    }
    throw std::logic_error("Неизвестный тип события");
}
const char* statusName(RequestStatus status) {
    switch (status) {
        case RequestStatus::Waiting: return "waiting";
        case RequestStatus::Assigned: return "assigned";
        case RequestStatus::InTransit: return "in_transit";
        case RequestStatus::Completed: return "completed";
    }
    throw std::logic_error("Неизвестный статус заявки");
}
template<class T> void optional(std::ostream& output, const std::optional<T>& value) {
    if (value) output << *value;
}
std::ostringstream csvStream() {
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << std::setprecision(std::numeric_limits<double>::max_digits10);
    return output;
}
}
std::vector<ScheduledRequest> readScenario(std::istream& input, int floors) {
    std::string line;
    if (!std::getline(input,line)) throw lineError(1, "отсутствует заголовок tick,origin,destination");
    if (line.compare(0,3,"\xEF\xBB\xBF") == 0) line.erase(0,3);
    const auto header = fields(line,1);
    if (header != std::array<std::string,3>{"tick","origin","destination"})
        throw lineError(1, "требуется заголовок tick,origin,destination");
    std::vector<ScheduledRequest> result;
    std::size_t number = 1;
    while (std::getline(input,line)) {
        ++number;
        if (trim(line).empty()) continue;
        const auto row = fields(line,number);
        const auto tick = integer<Tick>(row[0],number,"tick");
        const auto origin = integer<int>(row[1],number,"origin");
        const auto destination = integer<int>(row[2],number,"destination");
        if (origin < 1 || origin > floors || destination < 1 || destination > floors)
            throw lineError(number, "этажи должны быть в диапазоне 1.." + std::to_string(floors));
        if (origin == destination) throw lineError(number, "этажи отправления и назначения совпадают");
        result.push_back({tick,origin,destination});
    }
    if (!input.eof()) throw std::runtime_error("Ошибка чтения сценария после строки " + std::to_string(number));
    return result;
}
std::vector<ScheduledRequest> readScenarioFile(const std::filesystem::path& path, int floors) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Не удалось открыть сценарий: " + path.string());
    return readScenario(input,floors);
}
void exportResults(const SimulationSnapshot& snapshot, const std::filesystem::path& directory,
                   const std::filesystem::path& protected_input) {
    // Сначала формируем содержимое в памяти: все три файла используют один снимок.
    auto events = csvStream();
    events << "tick,event,elevator_id,request_id,floor\n";
    for (const auto& event : snapshot.events) {
        events << event.tick << ',' << eventName(event.type) << ',';
        optional(events,event.elevator_id); events << ','; optional(events,event.request_id);
        events << ',' << event.floor << '\n';
    }
    auto requests = csvStream();
    requests << "id,origin,destination,created_at,boarded_at,completed_at,elevator_id,status\n";
    for (const auto& request : snapshot.requests) {
        requests << request.id << ',' << request.origin << ',' << request.destination << ',' << request.created_at << ',';
        optional(requests,request.boarded_at); requests << ','; optional(requests,request.completed_at);
        requests << ','; optional(requests,request.elevator_id); requests << ',' << statusName(request.status) << '\n';
    }
    auto report = csvStream();
    const auto metrics = Statistics::compute(snapshot.requests);
    report << "metric,value\nrun_status," << (snapshot.finished ? "complete" : "incomplete")
           << "\nnext_tick," << snapshot.next_tick << "\ncreated," << metrics.created
           << "\ncompleted," << metrics.completed << "\nunfinished," << metrics.unfinished
           << "\nscheduled_pending," << snapshot.scheduled_pending
           << "\naverage_wait_ticks,"; optional(report,metrics.average_wait);
    report << "\nmaximum_wait_ticks,"; optional(report,metrics.maximum_wait);
    report << "\naverage_ride_ticks,"; optional(report,metrics.average_ride);
    report << "\nfloors," << snapshot.config.floors << "\nelevators," << snapshot.config.elevators
           << "\ncapacity," << snapshot.config.capacity << "\ntravel_ticks," << snapshot.config.travel_ticks
           << "\ndoor_ticks," << snapshot.config.door_ticks << '\n';
    const std::array<std::string,3> names{"events.csv","requests.csv","report.csv"};
    const std::array<std::string,3> contents{events.str(),requests.str(),report.str()};
    try {
        if (!protected_input.empty()) {
            const auto input = std::filesystem::weakly_canonical(protected_input);
            for (const auto& name : names) {
                const auto target = directory / name;
                if (std::filesystem::weakly_canonical(target) == input ||
                    (std::filesystem::exists(target) && std::filesystem::equivalent(target,protected_input)))
                    throw std::runtime_error("Путь экспорта совпадает с исходным сценарием: " + target.string());
            }
        }
        std::filesystem::create_directories(directory);
        for (std::size_t i = 0; i < names.size(); ++i) {
            const auto target = directory / names[i];
            std::ofstream output;
            output.exceptions(std::ios::badbit | std::ios::failbit);
            output.open(target,std::ios::binary | std::ios::trunc);
            output << contents[i];
            output.flush();
            output.close(); // Проверяем и ошибки отложенной записи.
        }
    } catch (const std::exception& error) {
        throw ExportError("Экспорт не завершён; файлы могут быть неполными: " + std::string(error.what()));
    }
}
} // namespace elevator

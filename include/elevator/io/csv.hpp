#pragma once

#include "elevator/simulation.hpp"
#include <filesystem>
#include <istream>
#include <stdexcept>
#include <vector>

namespace elevator {
class ExportError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};
// Полностью читает и проверяет CSV; ошибки содержат номер исходной строки.
std::vector<ScheduledRequest> readScenario(std::istream& input, int floors);
std::vector<ScheduledRequest> readScenarioFile(const std::filesystem::path& path, int floors);
// Получает согласованный снимок; не изменяет модель. При ошибке бросает исключение.
void exportResults(const SimulationSnapshot& snapshot, const std::filesystem::path& directory,
                   const std::filesystem::path& protected_input = {});
} // namespace elevator

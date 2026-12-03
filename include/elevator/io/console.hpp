#pragma once
#include "elevator/simulation.hpp"
#include <iosfwd>
#include <filesystem>
namespace elevator {
void printStatus(const Simulation& simulation, std::ostream& output);
void printEvents(const Simulation& simulation, std::ostream& output);
void printMetrics(const Simulation& simulation, std::ostream& output);
// Возвращает путь загруженного сценария, чтобы автоматический экспорт его не перезаписал.
std::filesystem::path runConsole(Simulation& simulation, std::istream& input, std::ostream& output,
                                 std::filesystem::path scenario_path = {});
} // namespace elevator

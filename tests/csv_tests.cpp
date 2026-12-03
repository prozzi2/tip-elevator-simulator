#include "elevator/io/csv.hpp"
#include "elevator/io/console.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

using namespace elevator;
namespace fs = std::filesystem;
namespace {
void require(bool ok, const std::string& message) { if (!ok) throw std::runtime_error(message); }
template<class Exception = std::exception, class F> std::string rejects(F action) {
    try { action(); } catch (const Exception& error) { return error.what(); }
    throw std::runtime_error("Expected an exception");
}
struct Temp {
    fs::path path;
    Temp() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (int i = 0; i < 100; ++i) {
            path = fs::temp_directory_path() / ("elevator-csv-" + std::to_string(stamp) + "-" + std::to_string(i));
            if (fs::create_directory(path)) return;
        }
        throw std::runtime_error("Cannot create test directory");
    }
    ~Temp() { std::error_code ignored; fs::remove_all(path,ignored); }
};
void write(const fs::path& path, const std::string& text) { std::ofstream f(path); f << text; if (!f) throw std::runtime_error("Test write failed"); }
std::string read(const fs::path& path) { std::ifstream f(path); if (!f) throw std::runtime_error("Missing output"); return {std::istreambuf_iterator<char>(f),{}}; }
std::vector<ScheduledRequest> parse(const std::string& text) { std::istringstream input(text); return readScenario(input,10); }
void parsing() {
    const auto entries = parse("\xEF\xBB\xBFtick, origin, destination\r\n\n0, 1, 3\r\n 12, 3, 1 \r\n");
    require(entries.size() == 2 && entries[0].tick == 0 && entries[1].tick == 12, "BOM, CRLF, spaces or blanks");
    require(parse("tick,origin,destination\n").empty(), "Header-only scenario");
    rejects([] { parse(""); });
    rejects([] { parse("time,origin,destination\n0,1,3\n"); });
    for (const std::string row : {"-1,1,3","1.5,1,3","18446744073709551616,1,3",",1,3",
                                "0,0,3","0,1,11","0,2,2","0,1,2,3","0,1","0,x,3","0,1,3extra"}) {
        const auto error = rejects([&] { parse("tick,origin,destination\n0,1,3\n" + row + "\n"); });
        require(error.find("Строка 3") != std::string::npos, "Lost original line number: " + row);
    }
}
void schedule() {
    Simulation model;
    model.setScenario(parse("tick,origin,destination\n8,1,4\n0,1,3\n8,1,5\n"));
    require(!model.finished() && model.pendingScheduled() == 3 && model.requests().empty(), "Future calls created early");
    model.step();
    require(model.requests().size() == 1 && model.requests()[0].destination == 3, "Unsorted source not scheduled");
    while (model.nextTick() < 8) model.step();
    require(model.requests().size() == 1 && !model.finished(), "Premature completion before late calls");
    model.step();
    auto requests = model.requests();
    require(requests.size() == 3 && requests[1].created_at == 8 && requests[2].created_at == 8, "Wrong arrival tick");
    require(requests[1].destination == 4 && requests[2].destination == 5, "Same-tick file order lost");
    require(model.runUntilDone() && model.metrics().completed == 3, "Scenario did not finish");
    Simulation paused;
    paused.setScenario({{0,1,3}}); paused.pause();
    require(!paused.step() && paused.requests().empty(), "Pause generated calls");
    paused.resume(); require(paused.runUntilDone(), "Scenario cannot resume");
}
void atomicLoad() {
    Simulation model;
    rejects([&] { model.setScenario({{0,1,3},{2,1,100}}); });
    require(model.pendingScheduled() == 0 && model.requests().empty(), "Partially applied invalid vector");
    const auto error = rejects([&] {
        model.setScenario(parse("tick,origin,destination\n0,1,3\n4,4,4\n"));
    });
    require(error.find("Строка 3") != std::string::npos && model.events().empty(), "Parser partially mutated model");
    model.setScenario({{0,1,3}});
    rejects<std::logic_error>([&] { model.setScenario({}); });
    require(model.pendingScheduled() == 1, "Rejected reload replaced scenario");
    Simulation active; active.step();
    rejects<std::logic_error>([&] { active.setScenario({{2,1,3}}); });
    Simulation manual; manual.addRequest(1,3);
    rejects<std::logic_error>([&] { manual.setScenario({{2,1,3}}); });
}
void csvExport() {
    Temp temp;
    Simulation model; model.addRequest(1,3); model.runUntilDone();
    const auto before = model.events().size();
    exportResults(model.snapshot(),temp.path / "result");
    const auto report = read(temp.path/"result/report.csv");
    require(report.find("run_status,complete\n") != std::string::npos &&
            report.find("completed,1\n") != std::string::npos &&
            report.find("average_wait_ticks,0\n") != std::string::npos &&
            report.find("average_ride_ticks,3\n") != std::string::npos, "Wrong report metrics");
    require(read(temp.path/"result/requests.csv").find("0,1,3,0,0,3,1,completed\n") != std::string::npos, "Wrong request CSV");
    require(read(temp.path/"result/events.csv").find("0,created,,0,1\n") != std::string::npos, "Optional IDs or ID zero lost");
    exportResults(model.snapshot(),temp.path / "result");
    require(read(temp.path/"result/report.csv") == report && model.events().size() == before, "Export changed data");
    Simulation empty;
    exportResults(empty.snapshot(),temp.path / "empty");
    require(read(temp.path/"empty/report.csv").find("average_wait_ticks,\n") != std::string::npos, "Missing metric written as zero");
}
void incomplete() {
    Temp temp;
    Simulation model;
    model.setScenario({{0,1,10},{100,1,3}});
    require(!model.runUntilDone(2), "Short run should hit limit");
    model.stop();
    exportResults(model.snapshot(),temp.path);
    const auto report = read(temp.path/"report.csv");
    require(report.find("run_status,incomplete\n") != std::string::npos &&
            report.find("unfinished,1\n") != std::string::npos &&
            report.find("scheduled_pending,1\n") != std::string::npos, "Incomplete run hides future calls");
}
void exportErrors() {
    Temp temp;
    Simulation model;
    write(temp.path/"not-directory","keep");
    rejects<ExportError>([&] { exportResults(model.snapshot(),temp.path/"not-directory"); });
    require(read(temp.path/"not-directory") == "keep", "Destroyed existing regular file");
    const auto input = temp.path/"report.csv";
    const std::string scenario = "tick,origin,destination\n0,1,3\n";
    write(input,scenario);
    rejects<ExportError>([&] { exportResults(model.snapshot(),temp.path,input); });
    require(read(input) == scenario && !fs::exists(temp.path/"events.csv"), "Overwrote input scenario");
    // Важна проверка закрытия/записи, а не только создания каталога.
    fs::create_directory(temp.path/"blocked");
    fs::create_directory(temp.path/"blocked/events.csv");
    rejects<ExportError>([&] { exportResults(model.snapshot(),temp.path/"blocked"); });
}
void fileRepeatability() {
    Temp temp;
    const auto input = temp.path/"input.csv";
    write(input,"tick,origin,destination\n0,1,3\n9,3,7\n9,5,1\n");
    for (const auto& dir : {"first","second"}) {
        Simulation model;
        model.setScenario(readScenarioFile(input,10));
        require(model.runUntilDone(), "File scenario did not finish");
        exportResults(model.snapshot(),temp.path/dir,input);
    }
    for (const auto& file : {"events.csv","requests.csv","report.csv"})
        require(read(temp.path/"first"/file) == read(temp.path/"second"/file), "Different CSV outputs on repeat");
    rejects([&] { readScenarioFile(temp.path/"missing.csv",10); });
}
void consoleFiles() {
    Temp temp;
    const auto scenario = temp.path/"with spaces.csv";
    const auto destination = temp.path/"saved files";
    write(scenario,"tick,origin,destination\n4,1,3\n");
    Simulation model;
    std::istringstream input("load \"" + scenario.string() + "\"\nrun\nsave \"" + destination.string() + "\"\nstop\n");
    std::ostringstream output;
    require(runConsole(model,input,output) == scenario && model.metrics().completed == 1, "Quoted load failed");
    require(fs::exists(destination/"report.csv"), "Quoted save failed");
    Simulation failing;
    std::istringstream bad("save \"" + scenario.string() + "\"\n");
    rejects<ExportError>([&] { runConsole(failing,bad,output); });
    require(failing.stopped(), "Export failure left workers running");
}
}
int main(int argc, char** argv) {
    const std::vector<std::pair<std::string,std::function<void()>>> cases = {
        {"parsing",parsing},{"schedule",schedule},{"atomic_load",atomicLoad},{"export",csvExport},
        {"incomplete",incomplete},{"export_errors",exportErrors},{"repeatability",fileRepeatability},{"console_files",consoleFiles}
    };
    try {
        if (argc != 2) throw std::runtime_error("Expected test name");
        for (const auto& test : cases) if (test.first == argv[1]) {
            test.second(); std::cout << "PASS " << test.first << '\n'; return 0;
        }
        throw std::runtime_error("Unknown test case");
    } catch (const std::exception& error) { std::cerr << "FAIL: " << error.what() << '\n'; return 1; }
}

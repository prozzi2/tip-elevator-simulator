cmake_minimum_required(VERSION 3.21)
project(ElevatorSimulator VERSION 0.3.0 LANGUAGES CXX)

# Отдельный рабочий поток для каждой кабины.
find_package(Threads REQUIRED)

add_library(elevator_core
    src/model/elevator.cpp
    src/simulation.cpp
    src/dispatch/dispatcher.cpp
    src/statistics/statistics.cpp
    src/io/console.cpp
    src/io/csv.cpp
)
add_library(elevator::core ALIAS elevator_core)
target_include_directories(elevator_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_compile_features(elevator_core PUBLIC cxx_std_17)
set_target_properties(elevator_core PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(elevator_core PUBLIC Threads::Threads)

add_executable(elevator_simulator app/main.cpp)
target_link_libraries(elevator_simulator PRIVATE elevator::core)
set_target_properties(elevator_simulator PROPERTIES CXX_EXTENSIONS OFF)

foreach(target IN ITEMS elevator_core elevator_simulator)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /utf-8)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endforeach()

install(TARGETS elevator_simulator RUNTIME DESTINATION bin)
install(FILES examples/basic.csv DESTINATION share/elevator-simulator/examples)
install(FILES docs/DEPLOYMENT.md DESTINATION share/elevator-simulator)


include(CTest)
if(BUILD_TESTING)
    add_executable(elevator_tests tests/core_tests.cpp)
    target_link_libraries(elevator_tests PRIVATE elevator::core)
    set_target_properties(elevator_tests PROPERTIES CXX_EXTENSIONS OFF)
    foreach(case IN ITEMS initial config invalid_request trip timing simultaneous
                          capacity pickup nearest pause stop repeatable load console)
        add_test(NAME core_${case} COMMAND elevator_tests ${case})
        set_tests_properties(core_${case} PROPERTIES TIMEOUT 30)
    endforeach()

    add_executable(elevator_csv_tests tests/csv_tests.cpp)
    target_link_libraries(elevator_csv_tests PRIVATE elevator::core)
    set_target_properties(elevator_csv_tests PROPERTIES CXX_EXTENSIONS OFF)
    foreach(case IN ITEMS parsing schedule atomic_load export incomplete export_errors repeatability console_files)
        add_test(NAME csv_${case} COMMAND elevator_csv_tests ${case})
        set_tests_properties(csv_${case} PROPERTIES TIMEOUT 30)
    endforeach()
    add_test(NAME csv_cli COMMAND ${CMAKE_COMMAND}
        "-DAPP=$<TARGET_FILE:elevator_simulator>"
        "-DTEST_DIR=${CMAKE_CURRENT_BINARY_DIR}/csv-cli-test"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_csv.cmake")
    set_tests_properties(csv_cli PROPERTIES TIMEOUT 30)
endif()

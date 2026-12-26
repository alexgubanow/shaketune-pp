cmake_minimum_required(VERSION 3.25)
project(shaketune VERSION 0.5.0 LANGUAGES CXX)

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 11)
  message(FATAL_ERROR "g++ 11 or later is needed (Debian 12 has 12); on older systems use the prebuilt binary")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(SHAKETUNE_STATIC "Link everything statically, so that the binary runs on any distribution" OFF)

set(CPLOTPLOT_BUILD_TESTS OFF)
set(CPLOTPLOT_BUILD_EXAMPLES OFF)
add_subdirectory(third_party/cplotplot EXCLUDE_FROM_ALL SYSTEM)
add_library(header_libraries INTERFACE)
target_include_directories(header_libraries SYSTEM INTERFACE
  third_party/cli11 third_party/fmt third_party/json third_party/pocketfft)
target_compile_definitions(header_libraries INTERFACE FMT_HEADER_ONLY POCKETFFT_NO_MULTITHREADING)

add_library(shaketune_core STATIC
  src/accelerometer.cpp
  src/axes_map.cpp
  src/axes_map_calibration.cpp
  src/belts_comparison.cpp
  src/belts_graph.cpp
  src/belts_report.cpp
  src/file_descriptor.cpp
  src/gcode_motion.cpp
  src/graph_file.cpp
  src/input_shaping.cpp
  src/json_file.cpp
  src/klipper_client.cpp
  src/macro_parameters.cpp
  src/macro_service.cpp
  src/measurement_quality.cpp
  src/motion_session.cpp
  src/numeric.cpp
  src/peaks.cpp
  src/printer_state.cpp
  src/recording.cpp
  src/resonance_test.cpp
  src/shaper.cpp
  src/shaper_calibration.cpp
  src/shaper_graph.cpp
  src/shaper_report.cpp
  src/spectrum.cpp
  src/text.cpp
  src/timestamp.cpp
  src/static_frequency_graph.cpp
  src/static_frequency_report.cpp
  src/static_frequency_test.cpp
  src/stop_signals.cpp
  src/vibration_recordings.cpp
  src/vibration_sweep.cpp
  src/vibrations_graph.cpp
  src/vibrations_profile.cpp
  src/vibrations_report.cpp
  src/vibrations_test.cpp)
target_include_directories(shaketune_core PUBLIC src)
target_link_libraries(shaketune_core
  PUBLIC header_libraries
  PRIVATE CPlotPlot::cplotplot)
target_compile_options(shaketune_core PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow
  -ffp-contract=off)

set(licences ${PROJECT_BINARY_DIR}/licences.txt)
include(cmake/CollectLicences.cmake)
collect_licences(${licences})
set(licences_source ${PROJECT_BINARY_DIR}/licences.cpp)
add_custom_command(OUTPUT ${licences_source}
  COMMAND ${CMAKE_COMMAND} -DINPUT=${licences} -DOUTPUT=${licences_source} -DNAMESPACE=shaketune
    -DSYMBOL=kLicences -P ${PROJECT_SOURCE_DIR}/third_party/cplotplot/cmake/EmbedFile.cmake
  DEPENDS ${licences} VERBATIM)

add_executable(shaketune src/main.cpp src/licences.cpp ${licences_source})
target_compile_definitions(shaketune PRIVATE SHAKETUNE_VERSION="${PROJECT_VERSION}")
target_link_libraries(shaketune PRIVATE shaketune_core)
target_compile_options(shaketune PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
if(SHAKETUNE_STATIC)
  target_link_options(shaketune PRIVATE -static)
endif()

include(CTest)
if(BUILD_TESTING)
  add_executable(core_test
    tests/axes_map_test.cpp
    tests/belts_test.cpp
    tests/complete_test.cpp
    tests/klipper_test.cpp
    tests/macro_test.cpp
    tests/motion_test.cpp
    tests/shaper_test.cpp
    tests/simulated_printer.cpp
    tests/static_frequency_test.cpp
    tests/vibrations_test.cpp)
  target_include_directories(core_test SYSTEM PRIVATE third_party/doctest)
  target_link_libraries(core_test PRIVATE shaketune_core)
  if(SHAKETUNE_STATIC)
    target_link_options(core_test PRIVATE -static)
  endif()
  add_test(NAME core COMMAND core_test)
  add_test(NAME version COMMAND shaketune --version)
  set_tests_properties(version PROPERTIES PASS_REGULAR_EXPRESSION "^${PROJECT_VERSION}\n$")
  add_test(NAME licences COMMAND shaketune licences)
  set_tests_properties(licences PROPERTIES PASS_REGULAR_EXPRESSION "pocketfft.*GNU GENERAL PUBLIC LICENSE")
  find_program(CLANG_FORMAT clang-format)
  add_test(NAME coding_rules COMMAND ${CMAKE_COMMAND} -DROOT=${PROJECT_SOURCE_DIR}
    -DCLANG_FORMAT=$<$<BOOL:${CLANG_FORMAT}>:${CLANG_FORMAT}> -P ${PROJECT_SOURCE_DIR}/cmake/CodingRules.cmake)
endif()

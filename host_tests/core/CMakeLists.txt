# Host-side (no ESP-IDF) build and tests for the Grok-track core components.
#   cmake -S host_tests/core -B build/host-core && cmake --build build/host-core && ctest --test-dir build/host-core --output-on-failure
# Or simply: bash host_tests/core/run_tests.sh
cmake_minimum_required(VERSION 3.16)
project(flight_core_host C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(LOC "${ROOT}/components/core_location")
set(SOL "${ROOT}/components/core_solar")
set(BASE "${ROOT}/baseline/v0.3")

option(CORE_SANITIZE "Build tests with AddressSanitizer + UBSan" ON)
set(WARN -Wall -Wextra -Werror -pedantic)
if(CORE_SANITIZE)
  set(SAN -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
else()
  set(SAN "")
endif()

function(core_target tgt)
  target_compile_options(${tgt} PRIVATE ${WARN} ${SAN})
  target_link_options(${tgt} PRIVATE ${SAN})
endfunction()

add_library(core_location STATIC ${LOC}/core_location.c)
target_include_directories(core_location PUBLIC ${LOC}/include)
target_link_libraries(core_location PUBLIC m)
core_target(core_location)

add_library(core_location_nvs STATIC ${LOC}/core_location_nvs.c ${LOC}/test/mock/mock_nvs.c)
target_include_directories(core_location_nvs PUBLIC ${LOC}/include ${LOC}/test/mock)
target_link_libraries(core_location_nvs PUBLIC core_location)
core_target(core_location_nvs)

add_library(core_solar STATIC ${SOL}/core_solar.c)
target_include_directories(core_solar PUBLIC ${SOL}/include)
target_link_libraries(core_solar PUBLIC core_location m)
core_target(core_solar)

# Baseline v0.3 (recovered, owned by the integration lead) — compiled unchanged for cross-checks only.
add_library(baseline_v03 STATIC ${BASE}/location.c ${BASE}/airspace_core.c)
target_include_directories(baseline_v03 PUBLIC ${BASE})
target_link_libraries(baseline_v03 PUBLIC m)
target_compile_options(baseline_v03 PRIVATE -Wall -Wextra -Werror)

enable_testing()
function(core_test name src)
  add_executable(${name} ${src})
  target_include_directories(${name} PRIVATE ${LOC}/test)
  core_target(${name})
  target_link_libraries(${name} PRIVATE ${ARGN})
  add_test(NAME ${name} COMMAND ${name})
endfunction()

core_test(test_location ${LOC}/test/test_location.c core_location)
core_test(test_nvs_backend ${LOC}/test/test_nvs_backend.c core_location_nvs)
core_test(test_solar ${SOL}/test/test_solar.c core_solar)
core_test(test_baseline_compat ${LOC}/test/test_baseline_compat.c core_solar baseline_v03)

# Dev-time accuracy sweep against Skyfield/DE421 (not run by default; needs a CSV, see reference/).
add_executable(solar_sweep ${CMAKE_CURRENT_LIST_DIR}/solar_sweep.c)
core_target(solar_sweep)
target_link_libraries(solar_sweep PRIVATE core_solar)
if(SOLAR_SWEEP_CSV)
  add_test(NAME solar_sweep COMMAND solar_sweep ${SOLAR_SWEEP_CSV} 0.03)
endif()

cmake_minimum_required(VERSION 3.20)
project(FileSolver LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Speed and size: tuned for this CPU, whole-program optimization,
# dead code stripped, fully static so there are no DLLs to load.
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
add_compile_options(-O2 -march=native -ffunction-sections -fdata-sections)
add_compile_definitions(UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00)
add_link_options(-static -s -Wl,--gc-sections)

add_library(miniz STATIC third_party/miniz/miniz.c)
target_include_directories(miniz PUBLIC third_party/miniz)

set(FSOLVE_SOURCES
  src/fold.cpp
  src/matcher.cpp
  src/config.cpp
  src/classifier.cpp
  src/categorize.cpp
  src/academic.cpp
  src/semantic.cpp
  src/tsv.cpp
  src/journal.cpp
  src/review.cpp
  src/json.cpp
  src/ai.cpp
  src/commands.cpp
  src/process.cpp
  src/extract.cpp
  src/mover.cpp
  src/seen_cache.cpp
  src/log.cpp
  src/sorter.cpp
  src/watcher.cpp
  src/evaluate.cpp
  src/cli.cpp
)
set(FSOLVE_TESTS
  tests/test_main.cpp
  tests/test_fold.cpp
  tests/test_matcher.cpp
  tests/test_config.cpp
  tests/test_classifier.cpp
  tests/test_categorize.cpp
  tests/test_academic.cpp
  tests/test_semantic.cpp
  tests/test_records.cpp
  tests/test_ai.cpp
  tests/test_pipeline.cpp
  tests/test_commands.cpp
  tests/test_golden.cpp
  tests/test_process.cpp
  tests/test_extract.cpp
  tests/test_mover.cpp
  tests/test_seen_cache.cpp
  tests/test_sorter.cpp
  tests/test_watcher.cpp
  tests/test_evaluate.cpp
  tests/test_cli.cpp
)

add_library(fsolve_core STATIC ${FSOLVE_SOURCES})
target_include_directories(fsolve_core PUBLIC src)
target_compile_options(fsolve_core PRIVATE -Wall -Wextra)
target_link_libraries(fsolve_core PUBLIC miniz shell32 ole32 advapi32 uuid winhttp)

enable_testing()
add_executable(filesolver_tests ${FSOLVE_TESTS})
target_include_directories(filesolver_tests PRIVATE tests)
target_compile_definitions(filesolver_tests PRIVATE FSOLVE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_link_libraries(filesolver_tests PRIVATE fsolve_core ws2_32)
add_test(NAME unit COMMAND filesolver_tests)
# Console tool: --once, --dry-run, --install, --uninstall
add_executable(filesolver src/main.cpp)
target_compile_definitions(filesolver PRIVATE FSOLVE_CONSOLE=1)
target_link_libraries(filesolver PRIVATE fsolve_core)

# Windowless background watcher (started at login)
add_executable(filesolverw WIN32 src/main.cpp)
target_link_libraries(filesolverw PRIVATE fsolve_core)

# Keep a copy of the config next to the build outputs for local runs.
configure_file(config/subjects.cfg ${CMAKE_BINARY_DIR}/subjects.cfg COPYONLY)

install(TARGETS filesolver filesolverw RUNTIME DESTINATION .)
install(FILES config/subjects.cfg DESTINATION .)

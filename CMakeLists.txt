cmake_minimum_required(VERSION 3.16)
project(OpenForceGaugeBLENativeTests LANGUAGES CXX)

option(OPENFORCEGAUGE_SANITIZE "Enable address and undefined-behavior sanitizers" OFF)

add_library(openforcegauge_native
  src/CalibrationModel.cpp
  src/ProgressorCodec.cpp
  src/ProgressorSession.cpp
)
target_include_directories(openforcegauge_native PUBLIC src)
target_compile_features(openforcegauge_native PUBLIC cxx_std_11)
target_compile_options(openforcegauge_native PRIVATE -Wall -Wextra -Wpedantic -Werror)

add_executable(openforcegauge_tests test/native/test_main.cpp)
target_link_libraries(openforcegauge_tests PRIVATE openforcegauge_native)
target_compile_features(openforcegauge_tests PRIVATE cxx_std_11)
target_compile_options(openforcegauge_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)

if(OPENFORCEGAUGE_SANITIZE AND CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(openforcegauge_native PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
  target_compile_options(openforcegauge_tests PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
  target_link_options(openforcegauge_tests PRIVATE -fsanitize=address,undefined)
endif()

enable_testing()
add_test(NAME openforcegauge_tests COMMAND openforcegauge_tests)

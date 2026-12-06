add_executable(lamaj
  src/main.cpp
  src/virtual-machine.cpp
)

target_compile_options(lamaj PRIVATE
  $<$<COMPILE_LANGUAGE:CXX>:-Wno-writable-strings>
)

target_link_libraries(lamaj PRIVATE 
  runtime
  vm
  include
)

find_program(BASH_PROGRAM bash REQUIRED)
add_test(
    NAME regression_tests
    COMMAND "${BASH_PROGRAM}"
            "${CMAKE_CURRENT_SOURCE_DIR}/regression.sh"
)

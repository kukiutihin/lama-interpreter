add_executable(lamaj
  src/main.cpp
  src/virtual_machine.cpp
)

target_link_libraries(lamaj PRIVATE 
  runtime
  vm
  include
  bytecode_lib
)

find_program(BASH_PROGRAM bash REQUIRED)
add_test(
    NAME regression_tests
    COMMAND "${BASH_PROGRAM}"
            "${CMAKE_CURRENT_SOURCE_DIR}/regression.sh"
)

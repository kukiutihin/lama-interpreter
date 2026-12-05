add_executable(bytecode_tests
  bytecode_analyzer_tests.cpp
)

target_link_libraries(bytecode_tests PRIVATE
  bytecode_lib
  Catch2::Catch2WithMain
)

include(Catch)
catch_discover_tests(bytecode_tests)


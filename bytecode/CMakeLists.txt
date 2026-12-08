add_library(bytecode_lib INTERFACE)

target_include_directories(bytecode_lib
  INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(bytecode_lib INTERFACE
  runtime
  include
)

add_executable(statistics
  statistics.cpp
)
target_compile_options(statistics PRIVATE
  $<$<COMPILE_LANGUAGE:C, CXX>:-Wno-writable-strings>
)
target_link_libraries(statistics PRIVATE 
  bytecode_lib
)

add_executable(verifier
  verifier.cpp
)
target_compile_options(verifier PRIVATE
  $<$<COMPILE_LANGUAGE:C, CXX>:-Wno-writable-strings>
)
target_link_libraries(verifier PRIVATE 
  bytecode_lib
)

if(BUILD_TESTING)
  enable_testing()
  # add_subdirectory(tests)
endif()

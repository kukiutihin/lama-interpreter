add_executable(old_lamaj
  main.cpp
  virtual_machine.cpp
  bytecode_reader.cpp
)

target_compile_options(old_lamaj PRIVATE
  $<$<COMPILE_LANGUAGE:CXX>:-Wno-writable-strings>
)

target_link_libraries(old_lamaj PRIVATE 
  runtime
  vm
  include
)

#include "app_runtime.h"
#include "bytecode_reader.h"
#include "virtual_machine.h"

int main(int argc, char* argv[]) {
  if (argc != 2) failure("expected usage: app <path_to_bytecode>\n");

  BytecodeReader reader(argv[1]);
  auto bytecode = reader.readBytecode();

  GC gc;
  VirtualMachine vm(bytecode, gc);
  vm.interpret();
}

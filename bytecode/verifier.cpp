#include "app_bytecode.hpp"
#include "app_runtime.h"
#include "bytecode_verifier.h"

int main(int argc, char* argv[]) {
  if (argc != 2) failure("expected usage: app <path_to_bytecode>\n");

  BytecodeLoader loader(argv[1]);
  auto [mutableCode, bytecode] = loader.loadBytecode();

  BytecodeVerifier verifier(mutableCode, &bytecode);
  verifier.verify();
}


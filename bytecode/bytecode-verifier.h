#include <cstdint>
#include <vector>

#include "bytecode-analyzer.h"
#include "bytecode.h"
#include "reader.h"

using std::size_t;
using std::uint32_t;

class BytecodeVerifier {
  const bytecode* bc;
  byte_reader reader;

  std::vector<bool> visited;
  std::vector<bool> isSep;

  void verifyFrom(uint32_t offset, size_t stackDepth) {
    while (offset <= bc->code_size) {
      switch ()
    }
  }

 public:
  BytecodeVerifier(const bytecode* bc) : bc(bc) {
    reader_init(&reader, bc->code, bc->code_size);
  }

  void verify() {
    BytecodeAnalyzer ba(bc);
    auto [visited_, isSep_] = ba.reachability().unwrap();
    visited = std::move(visited_);
    isSep = std::move(isSep_);
    verifyFrom(0, 0);
  }
};

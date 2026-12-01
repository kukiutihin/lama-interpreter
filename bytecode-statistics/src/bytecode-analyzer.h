#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <span>
#include <utility>
#include <cstring>
#include <vector>

#include "disassemble.h"

extern "C" {
#include "bytecode.h"

extern _Noreturn void failure(char* s, ...);
}

using std::size_t;
using std::uint32_t;

using SingleFrequencies = std::vector<std::pair<uint32_t, uint32_t>>;
using PairFrequencies = std::vector<std::pair<uint32_t, uint32_t>>;

enum Mode { Single, Pair };

template <Mode M>
class BytecodeView {
  const bytecode* bc;

 public:
  explicit BytecodeView(const bytecode* bc) noexcept : bc(bc) {}

  uint32_t insnLen(uint32_t offset) const noexcept {
    static uint8_t dummy[1];
    static std::FILE* f = fmemopen(dummy, sizeof(dummy), "w");

    byte_reader reader{bc->code, bc->code_size, offset};
    return disassemble(f, &reader, bc);
  }

  std::span<const uint8_t> bytes(uint32_t offset) const noexcept {
    const uint8_t* p = bc->code + offset;
    if constexpr (M == Mode::Single) {
      return {p, insnLen(offset)};
    } else {
      uint32_t l1 = insnLen(offset);
      uint32_t l2 = insnLen(offset + l1);
      return {p, l1 + l2};
    }
  }
};

template <Mode M>
struct BytecodeLess {
  BytecodeView<M> view;

  bool operator()(uint32_t a, uint32_t b) const noexcept {
    if (a == b) return false;

    auto lhs = view.bytes(a);
    auto rhs = view.bytes(b);

    size_t minLen = std::min(lhs.size(), rhs.size());
    int cmp = std::memcmp(lhs.data(), rhs.data(), minLen);
    return cmp != 0 ? (cmp < 0) : (lhs.size() < rhs.size());
  }
};

template <Mode M>
struct BytecodeEqual {
  BytecodeView<M> view;

  bool operator()(uint32_t a, uint32_t b) const noexcept {
    if (a == b) return true;

    auto lhs = view.bytes(a);
    auto rhs = view.bytes(b);

    return lhs.size() == rhs.size() &&
           std::memcmp(lhs.data(), rhs.data(), lhs.size()) == 0;
  }
};

class WorkingSet {
  std::vector<bool> visited;
  std::vector<bool> isSep;
  std::vector<uint32_t> entries;

 public:
  WorkingSet(size_t codeSize, size_t setReserve) {
    visited = std::vector<bool>(codeSize);
    isSep = std::vector<bool>(codeSize);
    entries.reserve(setReserve);
  }

  WorkingSet(const WorkingSet&) = delete;
  WorkingSet(WorkingSet&& other) = default;

  bool setSeparator(uint32_t offset) {
    if (!isSep[offset]) {
      isSep[offset] = true;
      return true;
    } else
      return false;
  }

  bool visit(uint32_t offset) {
    if (!visited[offset]) {
      visited[offset] = true;
      return true;
    } else
      return false;
  }

  void push(uint32_t offset) {
    if (setSeparator(offset)) entries.push_back(offset);
  }

  uint32_t pop() {
    auto el = entries.back();
    entries.pop_back();
    return el;
  }

  bool empty() { return entries.empty(); }

  std::pair<std::vector<bool>, std::vector<bool>> unwrap() {
    return {std::move(visited), std::move(isSep)};
  }
};

class BytecodeAnalyzer {
  const bytecode* bc;

 public:
  BytecodeAnalyzer(const bytecode* bc) : bc(bc) {}

  WorkingSet reachability();

  SingleFrequencies countSingleFrequencies(const std::vector<bool>& visited);
  PairFrequencies countPairFrequencies(std::vector<bool>&& visited,
                                       std::vector<bool>&& isSep);

  void printStatistics();
};

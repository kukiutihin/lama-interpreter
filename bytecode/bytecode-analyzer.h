#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ranges>
#include <print>
#include <span>
#include <utility>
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
    if constexpr (M == Mode::Single)
      return {p, insnLen(offset)};
    else {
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

  void setSeparator(uint32_t offset) {
    if (!isSep[offset]) isSep[offset] = true;
  }

  bool visit(uint32_t offset) {
    if (visited[offset]) return false;
    visited[offset] = true;
    return true;
  }

  void push(uint32_t offset) {
    setSeparator(offset);
    if (!visited[offset]) {
      visited[offset] = true;
      entries.push_back(offset);
    }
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

  template <Mode M>
  std::vector<std::pair<uint32_t, uint32_t>> count(
      std::vector<uint32_t>&& insns, const bytecode* bc) {
    if (insns.empty()) return {};
    std::vector<std::pair<uint32_t, uint32_t>> result;

    BytecodeView<M> view(bc);
    BytecodeEqual eq{view};
    std::ranges::sort(insns, BytecodeLess{view});

    auto landmark = std::move(insns[0]);
    std::size_t curr = 1;
    for (auto&& el : insns | std::views::drop(1))
      if (eq(el, landmark))
        curr++;
      else {
        result.push_back({std::move(landmark), curr});
        landmark = el;
        curr = 1;
      }
    result.push_back({std::move(landmark), curr});
    std::ranges::sort(result, std::ranges::greater{},
                      &std::pair<uint32_t, uint32_t>::second);
    return result;
  }

 public:
  BytecodeAnalyzer(const bytecode* bc) : bc(bc) {}

  WorkingSet reachability() {
    byte_reader reader{bc->code, bc->code_size, 0};
    WorkingSet set(bc->code_size, bc->pubs_len);

    bytecode_iterator iter{};
    bytecode_pubs_init(&iter, bc);
    public_symbol symb{};

    while (bytecode_pubs_next(&iter, &symb)) {
      if (symb.code_offset < 0 || symb.code_offset >= bc->code_size)
        failure("Incorrect public symbol offset: %d, code size: %d",
                symb.code_offset, bc->code_size);
      set.push(symb.code_offset);
    }
    set.push(0);

    while (!set.empty()) {
      reader.pos = set.pop();

      while (reader.pos < reader.size) {
        auto info = getInfo(&reader, bc);

        if (info.hasTarget && info.target >= 0) set.push(info.target);
        if (info.breaksFlow) set.setSeparator(reader.pos);
        if (info.isEof || !set.visit(reader.pos)) break;
      }
    }

    return set;
  }

  SingleFrequencies countSingleFrequencies(const std::vector<bool>& visited) {
    if (visited.empty()) return {};

    std::vector<uint32_t> insns;
    for (uint32_t i = 0; i < visited.size(); i++)
      if (visited[i]) insns.push_back(i);

    return count<Mode::Single>(std::move(insns), bc);
  }

  PairFrequencies countPairFrequencies(std::vector<bool>&& visited,
                                       std::vector<bool>&& isSep) {
    if (visited.empty()) return {};

    BytecodeView<Mode::Pair> view(bc);
    std::vector<uint32_t> insns;

    uint32_t prev = 0;
    while (prev < visited.size() && !visited[prev]) prev++;
    if (prev == visited.size()) return {};

    bool hasPrev = true;
    uint32_t i = prev + view.insnLen(prev);

    while (i < visited.size()) {
      if (visited[i]) {
        if (!isSep[i] && hasPrev) insns.push_back(prev);
        prev = i;
        hasPrev = true;
        i += view.insnLen(i);
      } else {
        hasPrev = false;
        i++;
      }
    }

    return count<Mode::Pair>(std::move(insns), bc);
  }

  void printStatistics() {
    auto [visited, isSep] = reachability().unwrap();
    std::FILE* f = stdout;

    byte_reader reader;
    reader_init(&reader, bc->code, bc->code_size);

    auto single = countSingleFrequencies(visited);
    auto pair = countPairFrequencies(std::move(visited), std::move(isSep));

    auto printSingle = [&](auto s) {
      reader.pos = s.first;
      disassemble(f, &reader, bc);
      std::println(f, ": {}", s.second);
    };

    auto printPair = [&](auto p) {
      reader.pos = p.first;
      disassemble(f, &reader, bc);
      std::print(f, ", ");
      disassemble(f, &reader, bc);
      std::println(f, ": {}", p.second);
    };

    size_t s = 0;
    size_t p = 0;

    while (s < single.size() && p < pair.size())
      if (single[s].second >= pair[p].second)
        printSingle(single[s++]);
      else
        printPair(pair[p++]);

    while (s < single.size()) printSingle(single[s++]);
    while (p < pair.size()) printPair(pair[p++]);

    std::fclose(f);
  }
};

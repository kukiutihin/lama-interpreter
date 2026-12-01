#include "bytecode-analyzer.h"

#include <complex.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <print>
#include <ranges>
#include <sstream>
#include <string_view>
#include <utility>
#include <vector>

#include "bytecode.h"
#include "disassemble.h"
#include "reader.h"

using std::uint32_t;

WorkingSet BytecodeAnalyzer::reachability() {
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

    while (reader.pos < reader.size && set.visit(reader.pos)) {
      auto info = getInfo(&reader, bc);

      if (info.hasTarget && info.target >= 0) set.push(info.target);
      if (info.breaksFlow) set.setSeparator(reader.pos);
      if (info.isEof) break;
    }
  }

  return set;
}

void BytecodeAnalyzer::printStatistics() {
  auto [visited, isSep] = reachability().unwrap();

  std::stringstream buffer;
  char* insnBuffer = nullptr;
  size_t size = 0;
  std::FILE* f = open_memstream(&insnBuffer, &size);

  byte_reader reader;
  reader_init(&reader, bc->code, bc->code_size);

  auto readInsn = [&](std::size_t pos, char endChar) -> std::string_view {
    std::rewind(f);
    reader.pos = pos;

    disassemble(f, &reader, bc);
    std::fflush(f);

    if (size > 0 && insnBuffer[size - 1] == '\n')
      insnBuffer[size - 1] = endChar;
    return std::string_view(insnBuffer, size);
  };

  auto single = countSingleFrequencies(visited);
  auto pair = countPairFrequencies(std::move(visited), std::move(isSep));

  size_t s = 0;
  size_t p = 0;
  while (s < single.size() && p < pair.size()) {
    if (single[s].second >= pair[p].second) {
      buffer << readInsn(std::move(single[s].first), ':') << " "
             << std::move(single[s].second) << "\n";
      s++;
    } else {
      buffer << readInsn(std::move(pair[p].first), ',') << " ";
      buffer << readInsn(reader.pos, ':') << " " << std::move(pair[p].second)
             << "\n";
      p++;
    }
  }

  while (s < single.size()) {
    buffer << readInsn(std::move(single[s].first), ':') << " "
           << std::move(single[s].second) << "\n";
    s++;
  }

  while (p < pair.size()) {
    buffer << readInsn(std::move(pair[p].first), ',') << " ";
    buffer << readInsn(reader.pos, ':') << " " << std::move(pair[p].second)
           << "\n";
    p++;
  }

  std::fclose(f);
  std::free(insnBuffer);
  std::println("{}", buffer.str());
}

template <Mode M>
std::vector<std::pair<uint32_t, uint32_t>> count(std::vector<uint32_t>&& insns,
                                                 const bytecode* bc) {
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

SingleFrequencies BytecodeAnalyzer::countSingleFrequencies(
    const std::vector<bool>& visited) {
  if (visited.empty()) return {};

  std::vector<uint32_t> insns;
  for (uint32_t i = 0; i < visited.size(); i++)
    if (visited[i]) insns.push_back(i);

  return count<Mode::Single>(std::move(insns), bc);
}

PairFrequencies BytecodeAnalyzer::countPairFrequencies(
    std::vector<bool>&& visited, std::vector<bool>&& isSep) {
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

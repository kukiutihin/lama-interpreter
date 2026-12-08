#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <utility>

#include "app_runtime.h"
#include "bytecode.h"

extern "C" {
#include "opcodes.h"
}

using std::int32_t;
using std::size_t;
using std::uint8_t;

static constexpr size_t ELEMSIZE = sizeof(ptrt);
static constexpr size_t STACKSIZE = 64 * 1024 * ELEMSIZE;

class VirtualMachine {
  ptrt stack[STACKSIZE];

  const char* constantPool;
  const std::int32_t poolSize;

  const uint8_t* baseIp;
  const uint8_t* currentOpIp;
  const uint8_t* ip;

  size_t codeSize;
  size_t globalsCount;

  size_t fp;

 public:
  VirtualMachine(const bytecode* bytecode, const GC& gc)
      : constantPool(bytecode->string_table),
        poolSize(bytecode->string_table_size),
        baseIp(bytecode->code),
        currentOpIp(bytecode->code),
        ip(bytecode->code),
        codeSize(bytecode->code_size),
        globalsCount(bytecode->globals_count),
        fp(0) {
    initStack();
  }

  void interpret();
  void initStack();

 private:
  [[gnu::always_inline]] std::size_t ipOffset() { return ip - baseIp; }

  template <typename T>
  [[gnu::always_inline]] T read() {
    T var;
    std::memcpy(&var, ip, sizeof(T));
    ip += sizeof(T);
    return var;
  };

  [[gnu::always_inline]] std::int32_t i32() { return read<std::int32_t>(); };

  [[gnu::always_inline]] std::int32_t u8() { return read<std::uint8_t>(); };

  [[gnu::always_inline]] void jumpToIp(std::int32_t offset) {
    ip = baseIp + offset;
  };

  [[gnu::always_inline]] ptrt pop() {
    __gc_stack_bottom -= ELEMSIZE;
    return *reinterpret_cast<ptrt*>(__gc_stack_bottom);
  }

  [[gnu::always_inline]] ptrt top() const {
    return *reinterpret_cast<ptrt*>(__gc_stack_bottom - ELEMSIZE);
  }

  [[gnu::always_inline]] void stackSwap() {
    std::swap(*reinterpret_cast<ptrt*>(__gc_stack_bottom - ELEMSIZE),
              *reinterpret_cast<ptrt*>(__gc_stack_bottom - (ELEMSIZE * 2)));
  }

  [[gnu::always_inline]] void popN(size_t n) {
    __gc_stack_bottom -= (ELEMSIZE * n);
  }

  [[gnu::always_inline]] void stackJumpTo(size_t offsetEl) {
    __gc_stack_bottom = __gc_stack_top + (offsetEl * ELEMSIZE);
  }

  [[gnu::always_inline]] void push(ptrt value) {
    *reinterpret_cast<ptrt*>(__gc_stack_bottom) = value;
    __gc_stack_bottom += ELEMSIZE;
  }

  [[gnu::always_inline]] size_t stackOffset() const {
    return ((__gc_stack_bottom - __gc_stack_top) / ELEMSIZE);
  }

  // Returns pointer to an element by given offset (in elements)
  [[gnu::always_inline]] ptrt* byOffset(size_t offset) {
    return reinterpret_cast<ptrt*>((__gc_stack_top + (ELEMSIZE * offset)));
  }

  [[gnu::always_inline]] ptrt* getGlobal(int32_t index) {
    return byOffset(index);
  };

  [[gnu::always_inline]] ptrt* getLocal(int32_t index) {
    auto localsCount = *byOffset(fp - 1);
    return byOffset(fp + index);
  };

  [[gnu::always_inline]] ptrt* getArg(int32_t index) {
    auto argsCount = *byOffset(fp - 3);
    auto savedSP = UNBOX(*byOffset(fp - 6));
    return byOffset(savedSP + index);
  };

  [[gnu::always_inline]] ptrt* getClosure() { return byOffset(fp - 7); };

  [[gnu::always_inline]] ptrt getCapture(int32_t index) {
    auto capturesCount = *byOffset(fp - 2);
    auto closure = *getClosure();
    return reinterpret_cast<ptrt>(
        Belem(reinterpret_cast<void*>(closure), BOX(index + 1)));
  };

  [[gnu::always_inline]] const char* getLastTokenString() const {
    return opcode_to_string(*currentOpIp);
  };

  [[gnu::always_inline]] size_t getLastTokenOffset() const {
    return currentOpIp - baseIp;
  };

  [[gnu::always_inline]] static ptrt isClosure(ptrt value) {
    return UNBOX(Bclosure_tag_patt(reinterpret_cast<void*>(value))) > 0 ? 1 : 0;
  };

  [[gnu::always_inline]] static ptrt isSexp(ptrt value) {
    return UNBOX(Bsexp_tag_patt(reinterpret_cast<void*>(value))) > 0 ? 1 : 0;
  };

  [[gnu::always_inline]] static ptrt isArray(ptrt value) {
    return UNBOX(Barray_tag_patt(reinterpret_cast<void*>(value))) > 0 ? 1 : 0;
  };

  [[gnu::always_inline]] static ptrt isString(ptrt value) {
    return UNBOX(Bstring_tag_patt(reinterpret_cast<void*>(value))) > 0 ? 1 : 0;
  };

  [[gnu::always_inline]] ptrt* expectedClosure(ptrt* value) {
    if (!isClosure(*value))
      failure("expected closure: %s:%d", getLastTokenString(),
              getLastTokenOffset());
    return value;
  };

  [[gnu::always_inline]] ptrt expectedNum(ptrt value) {
    if (!UNBOXED(value))
      failure("expected a num, but received a ptr: %s:%d", getLastTokenString(),
              getLastTokenOffset());
    return value;
  };

  [[gnu::always_inline]] ptrt expectedAggregate(ptrt value) {
    if (!isClosure(value) && !isSexp(value) && !isArray(value) &&
        !isString(value))
      failure("expected an aggregate (indexable) (%s:%d)", getLastTokenString(),
              getLastTokenOffset());
    return value;
  };

  [[gnu::always_inline]] void prologue(int32_t localsCount,
                                       int32_t capturesCount,
                                       int32_t argsCount) {
    push(BOX(fp));
    push(BOX(argsCount));
    push(BOX(capturesCount));
    push(BOX(localsCount));
    fp = stackOffset();

    // reserving space in stack for locals
    for (size_t i = 0; i < localsCount; i++) push(BOX(0));
  };

  [[gnu::always_inline]] void callerSequence(int32_t argsCount,
                                             int32_t offset) {
    auto dest = *(baseIp + offset);
    push(BOX(stackOffset() - argsCount));   // saving sp
    push(BOX(reinterpret_cast<ptrt>(ip)));  // saving ip
    ip = baseIp + offset;
  };

  [[gnu::always_inline]] const char* getFromConstPool(int32_t offset) {
    return &constantPool[offset];
  }

  [[gnu::always_inline]] void callBuiltin(int32_t offset) {
    auto name = std::string_view(
        reinterpret_cast<const char*>(getFromConstPool(-offset - 1)));

    if (name == "write")
      push(Lwrite(pop()));

    else if (name == "read")
      push(Lread());

    else if (name == "length") {
      auto val = pop();
      push(Llength(reinterpret_cast<void*>(val)));

    } else if (name == "string") {
      auto val = pop();
      push(reinterpret_cast<ptrt>(Lstring(reinterpret_cast<aint*>(&val))));
    }
  };

  [[gnu::always_inline]] uint16_t unpackArgsCount(int32_t rawArgs) const {
    auto packed = static_cast<uint32_t>(rawArgs);
    uint16_t argsCount = static_cast<uint16_t>(packed & 0xFFFF);
    uint16_t maxDepth = static_cast<uint16_t>(packed >> 16);

    if (stackOffset() + maxDepth >= STACKSIZE)
      failure(
          "stack overflow: current depth %zu + max depth %u >= %zu (%s:%zu)",
          stackOffset(), maxDepth, STACKSIZE, getLastTokenString(),
          getLastTokenOffset());

    return argsCount;
  }
};

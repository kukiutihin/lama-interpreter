#include <unistd.h>

#include <cstdint>
#include <cstring>
#include <string_view>
#include <vector>

#include "app_runtime.h"
#include "bytecode.h"
#include "opcodes.h"
#include "reader.h"

using std::int32_t;
using std::size_t;
using std::uint16_t;
using std::uint32_t;
using std::uint8_t;

enum SlotKind : uint8_t { GLO, LOC, ARG, CLO };

class WorkingSet {
  std::vector<int32_t> entryDepth;
  std::vector<uint32_t> entries;

 public:
  WorkingSet(size_t codeSize, size_t setReserve) : entryDepth(codeSize, -1) {
    entries.reserve(setReserve);
  }

  WorkingSet(const WorkingSet&) = delete;
  WorkingSet(WorkingSet&&) = default;

  // returns true if offset needs to be explored, false if already visited
  // with matching depth. fails on stack depth mismatch.
  bool push(uint32_t offset, size_t depth = 0) {
    int32_t existing = entryDepth[offset];
    if (existing == -1) {
      entryDepth[offset] = static_cast<int32_t>(depth);
      entries.push_back(offset);
      return true;
    }

    if (existing != static_cast<int32_t>(depth))
      failure("stack depth mismatch at offset %u: expected %d, got %zu\n",
              offset, existing, depth);

    return false;
  }

  uint32_t pop() {
    auto el = entries.back();
    entries.pop_back();
    return el;
  }

  size_t depthAt(uint32_t offset) const {
    return static_cast<size_t>(entryDepth[offset]);
  }

  bool empty() const { return entries.empty(); }
};

class BytecodeVerifier {
  uint8_t* mutableCode;
  const bytecode* bc;
  byte_reader reader;

  void check(size_t bytesToRead) {
    if (reader.pos + bytesToRead > bc->code_size)
      failure(
          "attempt to read outside code boundaries, current position: %d, "
          "code "
          "size: %d, bytes to read: %d\n",
          reader.pos, bc->code_size, bytesToRead);
  }

  int32_t i32() {
    check(4);
    return reader_i32(&reader);
  }

  uint8_t u8() {
    check(1);
    return reader_u8(&reader);
  }

  void verifyFunc(uint32_t funcOffset, WorkingSet& funcs, WorkingSet& blocks) {
    reader.pos = funcOffset;

    auto firstOp = u8();
    if (firstOp != OP_BEGIN && firstOp != OP_BEGIN_CLOSURE)
      failure("expected OP_BEGIN or OP_BEGIN_CLOSURE at function offset %u\n",
              funcOffset);

    auto rawArgs = i32();
    // If maxDepth was already patched into the upper 16 bits, skip re-verifying
    if (static_cast<uint32_t>(rawArgs) >> 16) return;

    int32_t args = rawArgs & 0xFFFF;
    if (args < 0)
      failure("arguments count must be non-negative (offset: %u)\n",
              funcOffset);

    int32_t locals = i32();
    if (locals < 0)
      failure("local variables count must be non-negative (offset: %u)\n",
              funcOffset);

    int32_t captures = 0;
    bool isClosure = (firstOp == OP_BEGIN_CLOSURE);
    if (isClosure) {
      captures = i32();
      if (captures < 0)
        failure("captures count must be non-negative (offset: %u)\n",
                funcOffset);
    }

    uint32_t bodyStart = static_cast<uint32_t>(reader.pos);
    if (bodyStart >= bc->code_size)
      failure("unexpected end of bytecode after function header (offset: %u)\n",
              funcOffset);

    uint16_t maxDepth = 0;
    size_t current = bodyStart;
    size_t depth = 0;

    auto jump = [&](int32_t target) {
      if (target < 0 || static_cast<size_t>(target) >= bc->code_size)
        failure("incorrect jump target: %d, code size is %zu (offset: %zu)\n",
                target, bc->code_size, current);
      blocks.push(static_cast<uint32_t>(target), depth);
    };

    auto callTarget = [&](int32_t target) {
      if (target < 0 || static_cast<size_t>(target) >= bc->code_size)
        failure(
            "incorrect call/closure target: %d, code size is %zu (offset: "
            "%zu)\n",
            target, bc->code_size, current);
      funcs.push(static_cast<uint32_t>(target), 0);
    };

    auto global = [&](int32_t index) {
      if (index < 0 || index >= bc->globals_count)
        failure(
            "incorrect global variable index %d, number of global variables is "
            "%d (offset: %zu)\n",
            index, bc->globals_count, current);
    };

    auto local = [&](int32_t index) {
      if (index < 0 || static_cast<size_t>(index) >= locals)
        failure(
            "incorrect local variable index %d, number of local variables is "
            "%zu (offset: %zu)\n",
            index, locals, current);
    };

    auto argument = [&](int32_t index) {
      if (index < 0 || static_cast<size_t>(index) >= args)
        failure(
            "incorrect argument index %d, number of arguments is "
            "%zu (offset: %zu)\n",
            index, args, current);
    };

    auto capture = [&](int32_t index) {
      if (!isClosure)
        failure("closure capture instruction outside closure (offset: %zu)\n",
                current);
      if (index < 0 || index >= captures)
        failure(
            "incorrect closure capture index %d, number of captures is %d "
            "(offset: %zu)\n",
            index, captures, current);
    };

    auto pool = [&](int32_t poolOffset) {
      if (poolOffset < 0 || poolOffset >= bc->string_table_size)
        failure(
            "invalid constant pool offset %d, constant pool size is %d "
            "(offset: %zu)\n",
            poolOffset, bc->string_table_size, current);
    };

    auto push = [&](size_t n) {
      depth += n;
      if (depth > UINT16_MAX)
        failure("operand stack depth overflow (offset: %zu)\n", current);
      if (depth > maxDepth) maxDepth = static_cast<uint16_t>(depth);
    };

    auto pop = [&](size_t expected) {
      if (depth < expected)
        failure(
            "stack depth mismatch: expected %zu, but depth is only %zu "
            "(offset: %zu)\n",
            expected, depth, current);
      depth -= expected;
    };

    auto positive = [&](const char* label) {
      auto res = i32();
      if (res < 0)
        failure("%s must be non-negative (offset: %zu)\n", label, current);
      return res;
    };

    auto builtin = [&](int32_t offset) {
      auto poolOffset = -offset - 1;
      pool(poolOffset);
      std::string_view name = &bc->string_table[poolOffset];

      if (name == "write" || name == "length" || name == "string") {
        if (depth < 1)
          failure(
              "function %s accepts 1 argument, but stack is empty"
              "(offset: %zu)\n",
              name, current);
      }

      else if (name == "read")
        push(1);

      else
        failure("unknown function: %s (offset:%d)\n", name.data(), current);
    };

    blocks.push(bodyStart, 0);

    while (!blocks.empty()) {
      current = blocks.pop();
      depth = blocks.depthAt(static_cast<uint32_t>(current));
      reader.pos = current;

      while (current < bc->code_size) {
        auto op = u8();
        bool endOfBlock = false;

        switch (op) {
          case OP_BINOP_ADD ... OP_BINOP_OR:
            pop(2);
            push(1);
            break;

          case OP_CONST:
            i32();
            push(1);
            break;

          case OP_STRING:
            pool(i32());
            push(1);
            break;

          case OP_SEXP: {
            pool(i32());
            auto n = positive("sexpression arity");
            pop(static_cast<size_t>(n));
            push(1);
            break;
          }

          case OP_STA:
            pop(3);
            push(1);
            break;

          case OP_DROP:
            pop(1);
            break;

          case OP_DUP:
            pop(1);
            push(2);
            break;

          case OP_SWAP:
            pop(2);
            push(2);
            break;

          case OP_ELEM:
            pop(2);
            push(1);
            break;

          case OP_LD_GLO:
            global(i32());
            push(1);
            break;

          case OP_LD_LOC:
            local(i32());
            push(1);
            break;

          case OP_LD_ARG:
            argument(i32());
            push(1);
            break;

          case OP_LD_CLO:
            capture(i32());
            push(1);
            break;

          case OP_ST_GLO:
            global(i32());
            pop(1);
            push(1);
            break;

          case OP_ST_LOC:
            local(i32());
            pop(1);
            push(1);
            break;

          case OP_ST_ARG:
            argument(i32());
            pop(1);
            push(1);
            break;

          case OP_ST_CLO:
            capture(i32());
            pop(1);
            push(1);
            break;

          case OP_JMP:
            jump(i32());
            endOfBlock = true;
            break;

          case OP_CJMP_Z:
          case OP_CJMP_NZ: {
            auto target = i32();
            pop(1);
            jump(target);
            break;
          }

          case OP_BEGIN:
          case OP_BEGIN_CLOSURE:
            failure(
                "unexpected function header inside function body (offset: "
                "%zu)\n",
                current);

          case OP_CALL: {
            auto target = i32();
            auto argsCount = positive("arguments count");

            if (target < 0)
              builtin(target);
            else {
              pop(static_cast<size_t>(argsCount));
              callTarget(target);
              push(1);
            }

            break;
          }

          case OP_CALLC: {
            auto argsCount = positive("arguments count");
            // pops `argsCount` arguments + 1 closure, pushes 1 return value
            pop(static_cast<size_t>(argsCount) + 1);
            push(1);
            break;
          }

          case OP_END:
            if (depth != 1)
              failure("OP_END expects stack depth 1, got %zu (offset: %zu)\n",
                      depth, current);
            endOfBlock = true;
            break;

          case OP_CLOSURE: {
            auto target = i32();
            callTarget(target);
            auto capCount = positive("captures count");

            for (int32_t i = 0; i < capCount; ++i) {
              auto kind = u8();
              auto index = i32();
              switch (kind) {
                case GLO:
                  global(index);
                  break;
                case LOC:
                  local(index);
                  break;
                case ARG:
                  argument(index);
                  break;
                case CLO:
                  capture(index);
                  break;
                default:
                  failure("unknown capture kind: %u (offset: %zu)\n", kind,
                          current);
              }
            }
            push(1);
            break;
          }

          case OP_TAG:
            pool(i32());
            positive("sexpression fields count");
            pop(1);
            push(1);
            break;

          case OP_ARRAY:
            positive("array elements count");
            pop(1);
            push(1);
            break;

          case OP_FAIL:
            positive("line number");
            positive("column number");
            pop(1);
            endOfBlock = true;
            break;

          case OP_FAIL_KEEP:
            positive("line number");
            positive("column number");
            endOfBlock = true;
            break;

          case OP_LINE:
            positive("line number");
            break;

          case OP_PATT_STR_CMP:
            pop(2);
            push(1);
            break;

          case OP_PATT_STRING:
          case OP_PATT_ARRAY:
          case OP_PATT_SEXP:
          case OP_PATT_BOXED:
          case OP_PATT_UNBOXED:
          case OP_PATT_CLOSURE:
            pop(1);
            push(1);
            break;

          case OP_BARRAY: {
            auto n = positive("array elements count");
            pop(static_cast<size_t>(n));
            push(1);
            break;
          }

          case OP_EOF:
            failure("unexpected EOF inside function (offset: %zu)\n", current);

          default:
            failure("unknown opcode: %u (offset: %zu)\n", op, current);
        }

        if (endOfBlock) break;
        current = reader.pos;
      }
    }

    // Write maxDepth into upper 16 bits of argsCount in OP_BEGIN /
    // OP_BEGIN_CLOSURE
    std::memcpy(mutableCode + funcOffset + 1 + 2, &maxDepth, sizeof(uint16_t));
  }

 public:
  BytecodeVerifier(uint8_t* mutableCode, const bytecode* bc)
      : mutableCode(mutableCode), bc(bc), reader(bc->code, bc->code_size) {}

  void verify() {
    byte_reader reader{bc->code, bc->code_size, 0};

    WorkingSet funcs(bc->code_size, bc->pubs_len + 1);
    WorkingSet blocks(bc->code_size, 32);

    bytecode_iterator iter{};
    bytecode_pubs_init(&iter, bc);
    public_symbol symb{};

    while (bytecode_pubs_next(&iter, &symb)) {
      if (symb.code_offset < 0 || symb.code_offset >= bc->code_size)
        failure("Incorrect public symbol offset: %d, code size: %d",
                symb.code_offset, bc->code_size);
      funcs.push(static_cast<uint32_t>(symb.code_offset), 0);
    }
    funcs.push(0, 0);

    while (!funcs.empty()) verifyFunc(funcs.pop(), funcs, blocks);
  }
};

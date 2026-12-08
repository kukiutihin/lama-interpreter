#include "virtual_machine.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "app_runtime.h"
#include "bytecode_verifier.h"
#include "runtime_common.h"

extern "C" {
#include "opcodes.h"
}

void VirtualMachine::initStack() {
  __gc_stack_top = reinterpret_cast<size_t>(&stack[0]);
  __gc_stack_bottom = __gc_stack_top;

  // reserves space for globals in stack
  for (size_t i = 0; i < globalsCount; i++) push(BOX(0));

  // nobody saves ip for main function (call is not called)
  // we will save it here manually so that main can return control to EOF
  push(BOX(0));                                              // argc
  push(BOX(0));                                              // argv
  push(BOX(globalsCount));                                   // sp
  push(BOX(reinterpret_cast<ptrt>(baseIp + codeSize - 1)));  // ip
}

/* STACK layout
 *
 * -------------
 *     arg_1       <- saved sp
 * -------------
 *      ...
 * -------------
 *     arg_n
 * -------------
 *    closure      saved in CALLC
 * -------------
 *    saved sp     saved in CALL/CALLC
 * -------------
 *    saved ip     saved in CALL/CALLC
 * -------------
 *    saved fp     saved in BEGIN/BEGIN_CLOSURE
 * -------------
 *   argsCount     saved in BEGIN/BEGIN_CLOSURE
 * -------------
 * capturesCount   saved in BEGIN/BEGIN_CLOSURE
 * -------------
 *  locals count   saved in BEGIN/BEGIN_CLOSURE
 * -------------
 *    local_1      <- new fp
 * -------------
 *      ...
 * -------------
 *    local_n
 * -------------
 *  return value
 * -------------
 *                 <- sp
 */
void VirtualMachine::interpret() {
  static constexpr aint (*binopTable[])(void*, void*) = {
      Ls__Infix_43,    // OP_BINOP_ADD
      Ls__Infix_45,    // OP_BINOP_SUB
      Ls__Infix_42,    // OP_BINOP_MUL
      Ls__Infix_47,    // OP_BINOP_DIV
      Ls__Infix_37,    // OP_BINOP_MOD
      Ls__Infix_60,    // OP_BINOP_LT
      Ls__Infix_6061,  // OP_BINOP_LE
      Ls__Infix_62,    // OP_BINOP_GT
      Ls__Infix_6261,  // OP_BINOP_GE
      Ls__Infix_6161,  // OP_BINOP_EQ
      Ls__Infix_3361,  // OP_BINOP_NEQ
      Ls__Infix_3838,  // OP_BINOP_AND
      Ls__Infix_3333   // OP_BINOP_OR
  };

  while (true) {
    currentOpIp = ip++;

    switch (*currentOpIp) {
      case OP_BINOP_ADD ... OP_BINOP_OR: {
        auto b = pop();
        auto a = pop();

        if (*currentOpIp == OP_BINOP_DIV && a == 1)  // BOXED 0
          failure("attempt to divide by zero (%s:%d)", getLastTokenString(),
                  getLastTokenOffset());

        if (*currentOpIp != OP_BINOP_EQ) {
          expectedNum(a);
          expectedNum(b);
        }

        push(binopTable[*currentOpIp - OP_BINOP_ADD](
            reinterpret_cast<void*>(a), reinterpret_cast<void*>(b)));
        break;
      }

      case OP_CONST:
        push(BOX(i32()));
        break;

      case OP_STRING: {
        auto rawString = getFromConstPool(i32());
        auto ptr = Bstring(reinterpret_cast<aint*>(&rawString));
        push(reinterpret_cast<ptrt>(ptr));
        break;
      }

      case OP_SEXP: {
        auto tag = getFromConstPool(i32());
        push(LtagHash(reinterpret_cast<const char*>(tag)));

        auto n = i32();
        auto ptr =
            Bsexp(reinterpret_cast<aint*>(byOffset(stackOffset() - (n + 1))),
                  BOX(n + 1));

        popN(n + 1);
        push(reinterpret_cast<ptrt>(ptr));
        break;
      }

      case OP_STA: {
        auto value = pop();
        auto index = expectedNum(pop());
        auto aggregate = expectedAggregate(pop());

        auto updated = Bsta(reinterpret_cast<void*>(aggregate), index,
                            reinterpret_cast<void*>(value));
        push(reinterpret_cast<ptrt>(updated));
        break;
      }

      case OP_DROP:
        pop();
        break;

      case OP_DUP:
        push(top());
        break;

      case OP_SWAP:
        stackSwap();
        break;

      case OP_ELEM: {
        auto index = expectedNum(pop());
        auto aggregate = expectedAggregate(pop());
        auto value = Belem(reinterpret_cast<void*>(aggregate), index);
        push(reinterpret_cast<ptrt>(value));
        break;
      }

      case OP_LD_GLO: {
        auto index = i32();
        push(*getGlobal(index));
        break;
      }

      case OP_LD_LOC: {
        auto index = i32();
        push(*getLocal(index));
        break;
      }

      case OP_LD_ARG: {
        auto index = i32();
        push(*getArg(index));
        break;
      }

      case OP_LD_CLO: {
        auto index = i32();
        push(reinterpret_cast<ptrt>(getCapture(index)));
        break;
      }

      case OP_ST_GLO: {
        auto index = i32();
        *getGlobal(index) = top();
        break;
      }

      case OP_ST_LOC: {
        auto index = i32();
        *getLocal(index) = top();
        break;
      }

      case OP_ST_ARG: {
        auto index = i32();
        *getArg(index) = top();
        break;
      }

      case OP_ST_CLO: {
        auto index = i32();
        auto closure = *getClosure();

        auto capturesCount = *byOffset(fp - 2);
        if (index < 0 || index >= capturesCount)
          failure(
              "incorrect closure capture index: %d, number of captures: %d "
              "(%s:%s)",
              index, capturesCount, getLastTokenString(), getLastTokenOffset());

        push(reinterpret_cast<ptrt>(Bsta(reinterpret_cast<void*>(closure),
                                         BOX(index + 1),
                                         reinterpret_cast<void*>(pop()))));
        break;
      }

      case OP_JMP:
        jumpToIp(i32());
        break;

      case OP_CJMP_Z: {
        auto offset = i32();
        if (UNBOX(pop()) == 0) jumpToIp(offset);
        break;
      }

      case OP_CJMP_NZ: {
        auto offset = i32();
        if (UNBOX(pop()) != 0) jumpToIp(offset);
        break;
      }

      case OP_BEGIN: {
        auto argsCount = unpackArgsCount(i32());
        auto localsCount = i32();
        prologue(localsCount, 0, argsCount);
        break;
      }

      case OP_BEGIN_CLOSURE: {
        auto argsCount = unpackArgsCount(i32());
        auto localsCount = i32();
        auto capturesCount = i32();
        prologue(localsCount, capturesCount, argsCount);
        break;
      }

      case OP_CALL: {
        auto offset = i32();
        auto argsCount = i32();

        // positive offset points to internal function in bytecode
        // negative points to external (built-in) function
        if (offset >= 0)
          callerSequence(argsCount, offset);
        else
          callBuiltin(offset);

        break;
      }

      case OP_CALLC: {
        auto argsCount = i32();
        auto closureAddr =
            expectedClosure(byOffset(stackOffset() - argsCount - 1));
        auto closure = *closureAddr;
        auto offset = UNBOX(expectedNum(reinterpret_cast<ptrt>(
            Belem(reinterpret_cast<void*>(closure), BOX(0)))));  // closure[0]

        // [captures count][closure][arg_0]...[arg_n-1]...
        // ->
        // [arg_0]...[arg_n-1]...
        for (std::size_t i = 0; i < argsCount; i++)
          closureAddr[i] = closureAddr[i + 1];

        // ->
        // [arg_0]...[arg_n-1][closure][captures count]...
        pop();
        push(closure);

        callerSequence(argsCount + 1, offset);
        break;
      }

      case OP_END: {
        auto returnValue = pop();
        stackJumpTo(fp);
        pop();  // locals count
        pop();  // captures count
        pop();  // args count
        fp = UNBOX(pop());
        ip = reinterpret_cast<std::uint8_t*>(UNBOX(pop()));
        stackJumpTo(UNBOX(pop()));  // jumps to saved sp
        push(returnValue);
        break;
      }

      case OP_CLOSURE: {
        auto ipOffset = i32();
        auto capturesCount = i32();
        push(BOX(ipOffset));

        for (std::size_t i = 0; i < capturesCount; i++) {
          auto kind = u8();
          auto index = i32();

          switch (kind) {
            case GLO:  // global
              push(*getGlobal(index));
              break;

            case LOC:  // local
              push(*getLocal(index));
              break;

            case ARG:  // arg
              push(*getArg(index));
              break;

            case CLO:  // capture
              push(getCapture(index));
              break;

            default:
              failure("unknown capture kind: %d (%s:%d)", kind,
                      getLastTokenString(), getLastTokenOffset());
          }
        }

        auto closure = reinterpret_cast<ptrt>(
            Bclosure(reinterpret_cast<aint*>(
                         byOffset(stackOffset() - capturesCount - 1)),
                     BOX(capturesCount)));

        popN(capturesCount + 1);
        push(closure);
        break;
      }

      case OP_TAG: {
        auto name =
            LtagHash(reinterpret_cast<const char*>(getFromConstPool(i32())));
        auto fieldsCount = i32();
        push(Btag(reinterpret_cast<void*>(pop()), name, BOX(fieldsCount)));
        break;
      }

      case OP_ARRAY: {
        auto elementsCount = i32();
        push(Barray_patt(reinterpret_cast<void*>(pop()), BOX(elementsCount)));
        break;
      }

      case OP_FAIL: {
        auto line = i32();
        auto col = i32();
        pop();
        failure("Match error at %d:%d\n", line, col);
        break;
      }

      case OP_FAIL_KEEP: {
        auto line = i32();
        auto col = i32();
        failure("Match error at %d:%d\n", line, col);
        break;
      }

      case OP_LINE:
        i32();
        break;

      case OP_PATT_STR_CMP:
        push(Bstring_patt(reinterpret_cast<void*>(pop()),
                          reinterpret_cast<void*>(pop())));
        break;

      case OP_PATT_STRING:
        push(BOX(isString(pop())));
        break;

      case OP_PATT_ARRAY:
        push(BOX(isArray(pop())));
        break;

      case OP_PATT_SEXP:
        push(BOX(isSexp(pop())));
        break;

      case OP_PATT_BOXED:
        push(Bboxed_patt(reinterpret_cast<void*>(pop())));
        break;

      case OP_PATT_UNBOXED:
        push(Bunboxed_patt(reinterpret_cast<void*>(pop())));
        break;

      case OP_PATT_CLOSURE:
        push(BOX(isClosure(pop())));
        break;

      case OP_BARRAY: {
        auto n = i32();
        auto elems = byOffset(stackOffset() - n);
        auto array = Barray(reinterpret_cast<aint*>(elems), BOX(n));
        popN(n);
        push(reinterpret_cast<ptrt>(array));
        break;
      }

      case OP_EOF:
        return;

      default:
        failure("unknown token %d by %d", *currentOpIp, getLastTokenOffset());
    }
  }
}

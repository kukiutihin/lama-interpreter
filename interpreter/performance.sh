#!/usr/bin/env bash

LAMAC=lamac
ROOT="$(pwd)"
TEST="$(realpath "${1:-$ROOT/Lama/performance/Sort.lama}")"
NEW_INTERPRETER="$ROOT/build/interpreter/lamaj"
OLD_INTERPRETER="$ROOT/build/interpreter/old_interpreter/old_lamaj"
VERIFIER="$ROOT/build/bytecode/verifier"

BOLD='\033[1m'
RESET='\033[0m'

mkdir -p "$ROOT/perf"
cd "$ROOT/perf" || exit

cleanup() {
  cd "$ROOT" || exit
  rm -rf "$ROOT/perf"
}
trap cleanup EXIT

name=$(basename "$TEST" .lama)

"$LAMAC" "$TEST" -b || exit 1

declare -a NAMES=()
declare -a TIMES_NS=()

measure_standalone() {
  local label="$1"
  shift

  echo -e "${BOLD}Running: $label${RESET}"
  local start end elapsed sec
  start=$(date +%s%N)
  "$@" < /dev/null
  local rc=$?
  end=$(date +%s%N)

  if [ $rc -ne 0 ]; then
    echo "ERROR: $label exited with status $rc"
    echo
    return
  fi

  elapsed=$((end - start))
  sec=$(awk "BEGIN {printf \"%.3f\", $elapsed / 1000000000}")
  echo "Time: ${sec}s"
  echo
}

bench() {
  local label="$1"
  shift

  echo -e "${BOLD}Running: $label${RESET}"
  local start end elapsed sec
  start=$(date +%s%N)
  "$@" < /dev/null
  local rc=$?
  end=$(date +%s%N)

  if [ $rc -ne 0 ]; then
    echo "ERROR: $label exited with status $rc"
    echo
    return
  fi

  elapsed=$((end - start))
  sec=$(awk "BEGIN {printf \"%.3f\", $elapsed / 1000000000}")
  echo "Time: ${sec}s"
  echo

  NAMES+=("$label")
  TIMES_NS+=("$elapsed")
}

measure_standalone "verifier" "$VERIFIER" "$name.bc"
bench "lamaj (with verifier)" "$NEW_INTERPRETER" "$name.bc"
bench "old_lamaj (with runtime checks)" "$OLD_INTERPRETER" "$name.bc"
bench "lamac -s" "$LAMAC" -s "$TEST"
bench "lamac -i" "$LAMAC" -i "$TEST"

[ ${#TIMES_NS[@]} -eq 0 ] && exit 1

min_ns=${TIMES_NS[0]}
for t in "${TIMES_NS[@]}"; do
  if [ "$t" -lt "$min_ns" ]; then
    min_ns=$t
  fi
done

echo -e "${BOLD}RESULTS ($name)${RESET}"
for i in "${!NAMES[@]}"; do
  sec=$(awk "BEGIN {printf \"%.3f\", ${TIMES_NS[$i]} / 1000000000}")
  ratio=$(awk "BEGIN {printf \"%.2f\", ${TIMES_NS[$i]} / $min_ns}")
  if [ "${TIMES_NS[$i]}" -eq "$min_ns" ]; then
    printf "%-32s %8ss  (1.00x - FASTEST)\n" "${NAMES[$i]}:" "$sec"
  else
    printf "%-32s %8ss  (%sx slower)\n" "${NAMES[$i]}:" "$sec" "$ratio"
  fi
done

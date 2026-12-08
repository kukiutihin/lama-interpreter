Interpreter depends on the Lama runtime, clone Lama repository to the root.

### Build and run
```bash
cmake -B build 
cmake --build build --target lamaj
./build/interpreter/lamaj <bytecode file>
```

### Tests
Tests use the Lama compiler for comparison, so `lamac` must be available in PATH.

To run correctness tests use `./regression`, example:
```sh
./regression.sh

REGRESSION:
TEST: test001 PASSED
TEST: test002 PASSED
...
```

To run performance comparison test for interpreters use `./performance`, example:
```sh
Running: verifier
Time: 0.004s

Running: lamaj (with verifier)
Time: 0.415s

Running: old_lamaj (with runtime checks)
Time: 0.392s

Running: lamac -s
Time: 1.213s

Running: lamac -i
Time: 3.388s

RESULTS (Sort)
lamaj (with verifier):              0.415s  (1.06x slower)
old_lamaj (with runtime checks):    0.392s  (1.00x - FASTEST)
lamac -s:                           1.213s  (3.09x slower)
lamac -i:                           3.388s  (8.64x slower)
```

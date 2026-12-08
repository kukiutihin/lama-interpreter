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
Time: 0.526s

Running: old_lamaj (with runtime checks)
Time: 0.540s

Running: lamac -s
Time: 1.206s

Running: lamac -i
Time: 3.347s

RESULTS (Sort)
lamaj (with verifier):              0.526s  (1.00x - FASTEST)
old_lamaj (with runtime checks):    0.540s  (1.03x slower)
lamac -s:                           1.206s  (2.29x slower)
lamac -i:                           3.347s  (6.36x slower)
```

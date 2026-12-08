`verifier` validates the given `.bc` bytecode file:

```bash
cmake -B build 
cmake --build build --target verifier
./build/bytecode/verifier <bytecode file>
```

`verifier` also used by interpreter to statically validate bytecode before execution, eliminating most runtime checks.

`statistics` collects and prints the frequencies of instruction sequences in the given file:

```bash
cmake -B build 
cmake --build build --target statistics
./build/bytecode/statistics <bytecode file>
```

The program requires Lama repository cloned in root, operation demonstrated in CI.

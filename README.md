### Lama interpreter

A blazingly fast, zero-overhead and production ready bytecode interpreter and static analysis toolkit for the Lama programming language.

Modules:
- `/interpreter`: iterative Lama bytecode interpreter.
- `/bytecode`: tools for bytecode verification and collecting statistics.

### Testing 
```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build 
ctest --test-dir build --output-on-failure
```

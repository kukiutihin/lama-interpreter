#pragma once

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <utility>

#include "app_runtime.h"

extern "C" {
#include "bytecode.h"
}

using std::int32_t;
using std::size_t;
using std::uint32_t;
using std::uint8_t;

static const uint32_t MAGIC = 0x614D614C;  // LaMa
static const int32_t VERSION = 1;

struct BytecodeHeader {
  uint32_t magic;
  int32_t version;
  int32_t constPoolSize;
  int32_t globalsCount;
  int32_t importsCount;
  int32_t publicSymbolsCount;
};

class BytecodeLoader {
  int fd;
  void* data = nullptr;
  size_t dataSize = 0;

 public:
  BytecodeLoader(const char* path) {
    fd = open(path, O_RDONLY);
    if (fd < 0) failure("failed to open %s: %s\n", path, strerror(errno));
  }

  ~BytecodeLoader() {
    if (data && data != MAP_FAILED) munmap(data, dataSize);
  }

  std::pair<uint8_t*, bytecode> loadBytecode() {
    struct stat st;
    if (fstat(fd, &st) < 0)
      failure("failed to read from file: (fstat) %s\n", strerror(errno));

    // remember data ptr in class to call munmap in destructor
    data = mmap(nullptr, st.st_size, PROT_WRITE, MAP_PRIVATE, fd, 0);
    if (data == MAP_FAILED)
      failure("failed to read from file: (mmap) %s\n", strerror(errno));
    dataSize = static_cast<size_t>(st.st_size);
    close(fd);

    if (dataSize < sizeof(BytecodeHeader))
      failure("corrupted bytecode: file smaller than required header\n");

    BytecodeHeader header;
    std::memcpy(&header, data, sizeof(BytecodeHeader));

    if (header.magic != MAGIC)
      failure("unknown magic: %.4s , 'LaMa' expected\n",
              reinterpret_cast<const char*>(&header.magic));

    if (header.version != VERSION)
      failure("unknown bytecode version: %d , version 1 expected\n",
              header.version);

    if (header.constPoolSize < 0)
      failure("negative const pool size value: %d\n", header.constPoolSize);

    if (header.globalsCount < 0)
      failure("negative globals count value: %d\n", header.globalsCount);

    if (header.importsCount < 0)
      failure("negative imports count value: %d\n", header.importsCount);

    if (header.publicSymbolsCount < 0)
      failure("negative public symbols count value: %d\n",
              header.publicSymbolsCount);

    size_t minSize = sizeof(BytecodeHeader) + header.constPoolSize +
                     (header.importsCount * 4) +
                     (header.publicSymbolsCount * 9) + 1;  // OP_EOF

    if (dataSize < minSize) {
      failure("corrupted bytecode: file truncated\n");
    }

    auto base = reinterpret_cast<uint8_t*>(data);
    uint8_t* bytes = base + sizeof(BytecodeHeader);

    const char* stringTable = reinterpret_cast<const char*>(bytes);
    bytes += header.constPoolSize;

    const uint8_t* imports = bytes;
    bytes += header.importsCount * 4;

    const uint8_t* pubs = bytes;
    bytes += header.publicSymbolsCount * 9;

    const uint8_t* code = bytes;
    size_t codeSize = dataSize - minSize + 1;

    return {bytes,
            bytecode{
                .map_base = base,
                .map_size = dataSize,
                .version = header.version,
                .string_table = stringTable,
                .string_table_size = static_cast<size_t>(header.constPoolSize),
                .code = code,
                .code_size = codeSize,
                .pubs = pubs,
                .pubs_len = static_cast<size_t>(header.publicSymbolsCount),
                .imports = imports,
                .imports_len = static_cast<size_t>(header.importsCount),
                .globals_count = static_cast<size_t>(header.globalsCount),
                .name = nullptr,
            }};
  }
};

#include <cstdint>

#include "app_runtime.h"

extern "C" {
#include "reader.h"
}

using std::int32_t;
using std::size_t;
using std::uint32_t;
using std::uint8_t;

class ReaderW {
  byte_reader reader;
  const uint8_t* data;
  size_t codeSize;

  void check(uint32_t bytesToRead) {
    if (reader.pos + bytesToRead > codeSize)
      failure(
          "attempt to read outside code boundaries, current position: %d, code "
          "size: %d, bytes to read: %d",
          reader.pos, codeSize, bytesToRead);
  }

 public:
  ReaderW(const uint8_t* data, size_t codeSize)
      : data(data), codeSize(codeSize) {
    reader_init(&reader, data, codeSize);
  }

  int32_t readI32() {
    check(sizeof(int32_t));
    return reader_i32(&reader);
  };

  uint8_t readU8() {
    check(sizeof(uint8_t));
    return reader_u8(&reader);
  }

  uint32_t readU32() { return static_cast<uint32_t>(readI32()); }
};

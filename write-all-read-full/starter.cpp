// write_all / read_full: starter file. Code on top, tests in main() below.
#include <cassert>
#include <cerrno>
#include <functional>
#include <string>
#include <string_view>
#include <system_error>
#include <unistd.h>

// The system call is passed in, so the test can simulate a slow, interruptible device.
using WriteFn = std::function<ssize_t(int, const void*, size_t)>;

// Write every byte of data to fd. Return an error code if it can't.
std::error_code WriteAll(int fd, std::string_view data, const WriteFn& write_fn = ::write) {
  ssize_t n = write_fn(fd, data.data(), data.size());  // TODO: this isn't enough
  if (n < 0) return {errno, std::generic_category()};
  return {};
}

int main() {
  std::string sink;
  WriteFn slow = [&](int, const void* p, size_t n) -> ssize_t {  // writes at most 3 bytes per call
    size_t k = n < 3 ? n : 3;
    sink.append(static_cast<const char*>(p), k);
    return static_cast<ssize_t>(k);
  };
  assert(!WriteAll(-1, "hello, durable world", slow) && "WriteAll() should succeed despite short writes");
  assert(sink == "hello, durable world" && "WriteAll() should write every byte despite short writes");
}

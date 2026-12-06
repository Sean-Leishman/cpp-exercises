// write_all / read_full and an RAII file, one piece per stage.
#include <algorithm>
#include <cassert>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <functional>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>
#include <utility>

// The system call is passed in, so tests can simulate short writes and EINTR.
using WriteFn = std::function<ssize_t(int, const void*, size_t)>;
using ReadFn = std::function<ssize_t(int, void*, size_t)>;

// ---- Stage A + B: write every byte, retrying short writes and EINTR -----------------
std::error_code WriteAll(int fd, std::string_view data, const WriteFn& write_fn = ::write) {
  while (!data.empty()) {
    ssize_t n = write_fn(fd, data.data(), data.size());
    if (n < 0) {
      if (errno == EINTR) {
        continue;  // interrupted by a signal before writing anything: retry
      }
      return {errno, std::generic_category()};
    }
    data.remove_prefix(static_cast<size_t>(n));  // a short write is not an error: write the rest
  }
  return {};
}

// Read exactly `want` bytes unless the file ends first. Returns the bytes read.
std::error_code ReadFull(int fd, std::string& out, size_t want, const ReadFn& read_fn = ::read) {
  out.resize(want);
  size_t got = 0;
  while (got < want) {
    ssize_t n = read_fn(fd, out.data() + got, want - got);
    if (n < 0) {
      if (errno == EINTR) {
        continue;
      }
      out.resize(got);
      return {errno, std::generic_category()};
    }
    if (n == 0) {
      break;  // end of file: return what we have
    }
    got += static_cast<size_t>(n);
  }
  out.resize(got);
  return {};
}

// ---- Stage C: an RAII file that can be written durably -------------------------------
class File {
 public:
  static File Open(const std::string& path, int flags, std::error_code& ec, mode_t mode = 0644) {
    int fd = ::open(path.c_str(), flags | O_CLOEXEC, mode);
    if (fd < 0) {
      ec = {errno, std::generic_category()};
    }
    return File(fd);
  }
  File(File&& o) noexcept : fd_(std::exchange(o.fd_, -1)) {}
  File& operator=(File&& o) noexcept {
    if (this != &o) {
      CloseQuietly();
      fd_ = std::exchange(o.fd_, -1);
    }
    return *this;
  }
  File(const File&) = delete;
  File& operator=(const File&) = delete;
  ~File() {
    CloseQuietly();
  }  // destructors can't report errors: call Close() to check

  explicit operator bool() const {
    return fd_ >= 0;
  }
  int fd() const {
    return fd_;
  }
  std::error_code Write(std::string_view d) {
    return WriteAll(fd_, d);
  }
  std::error_code Sync() {
    return ::fsync(fd_) == 0 ? std::error_code{} : std::error_code{errno, std::generic_category()};
  }
  std::error_code Close() {  // the error from close() can mean an earlier write failed (e.g. NFS)
    int fd = std::exchange(fd_, -1);
    return fd >= 0 && ::close(fd) != 0 ? std::error_code{errno, std::generic_category()}
                                       : std::error_code{};
  }

 private:
  explicit File(int fd) : fd_(fd) {}
  void CloseQuietly() {
    if (fd_ >= 0) {
      ::close(fd_);
    }
    fd_ = -1;
  }  // never retry close on EINTR
  int fd_ = -1;
};

// Replace a file so readers see the old or the new contents, never half, even after a crash.
std::error_code WriteFileAtomically(const std::string& dir, const std::string& name,
                                    std::string_view data) {
  std::error_code ec;
  std::string tmp = dir + "/." + name + ".tmp", final_path = dir + "/" + name;
  File f = File::Open(tmp, O_WRONLY | O_CREAT | O_TRUNC, ec);
  if (ec) {
    return ec;
  }
  if ((ec = f.Write(data)) || (ec = f.Sync()) || (ec = f.Close())) {
    return ec;  // data durable first
  }
  if (::rename(tmp.c_str(), final_path.c_str()) != 0) {
    return {errno, std::generic_category()};
  }
  File d = File::Open(dir, O_RDONLY | O_DIRECTORY, ec);  // then make the rename durable
  if (ec) {
    return ec;
  }
  if ((ec = d.Sync())) {
    return ec;
  }
  return d.Close();
}

int main() {
  // TEST 1: write every byte despite short writes
  {
    std::string sink;
    // a fake write that writes at most 3 bytes per call
    WriteFn slow = [&](int, const void* p, size_t n) -> ssize_t {
      size_t k = n < 3 ? n : 3;
      sink.append(static_cast<const char*>(p), k);
      return static_cast<ssize_t>(k);
    };
    assert(!WriteAll(-1, "hello, durable world", slow) &&
           "WriteAll() should succeed despite short writes");
    assert(sink == "hello, durable world" &&
           "WriteAll() should write every byte despite short writes");
  }
  // END TEST 1
  // TEST 2: retry interruptions, report errors; ReadFull
  {  // a fake write that writes at most 3 bytes and is interrupted every other call
    std::string sink;
    int call = 0;
    WriteFn flaky = [&](int, const void* p, size_t n) -> ssize_t {
      if (++call % 2 == 0) {
        errno = EINTR;
        return -1;
      }
      size_t k = std::min<size_t>(n, 3);
      sink.append(static_cast<const char*>(p), k);
      return static_cast<ssize_t>(k);
    };
    assert(!WriteAll(-1, "hello, durable world", flaky) && sink == "hello, durable world" &&
           "WriteAll() should write every byte despite short writes and EINTR");
    WriteFn broken = [](int, const void*, size_t) -> ssize_t {
      errno = ENOSPC;
      return -1;
    };
    assert(WriteAll(-1, "x", broken) == std::errc::no_space_on_device &&
           "WriteAll() should report a failed write's errno");
    std::string src = "0123456789";
    size_t pos = 0;
    ReadFn trickle = [&](int, void* p, size_t n) -> ssize_t {  // returns 4 bytes at a time
      size_t k = std::min({n, size_t(4), src.size() - pos});
      std::memcpy(p, src.data() + pos, k);
      pos += k;
      return static_cast<ssize_t>(k);
    };
    std::string got;
    assert(!ReadFull(-1, got, 8, trickle) && got == "01234567" &&
           "ReadFull() should keep reading until n bytes arrive");
    assert(!ReadFull(-1, got, 8, trickle) && got == "89" &&
           "ReadFull() should return a short read at end of file, not an error");
  }
  // END TEST 2
  // TEST 3: an RAII file; replace a file durably
  {  // real files
    char dir_template[] = "/tmp/writeall_test_XXXXXX";
    std::string dir = ::mkdtemp(dir_template);
    assert(!WriteFileAtomically(dir, "config", "v1") &&
           "WriteFileAtomically() should create a new file");
    assert(!WriteFileAtomically(dir, "config", "version two") &&
           "WriteFileAtomically() should replace an existing file");
    std::error_code ec;
    File f = File::Open(dir + "/config", O_RDONLY, ec);
    assert(!ec && f && "File::Open() should open the written file");
    std::string got;
    assert(!ReadFull(f.fd(), got, 100) && got == "version two" &&
           "ReadFull() should read back the replaced contents");
    File moved = std::move(f);
    assert(!f && moved && !moved.Close() && !moved &&
           "moving a File should transfer the fd, and Close() should release it");
    ::unlink((dir + "/config").c_str());
    ::rmdir(dir.c_str());
  }
  // END TEST 3
  return 0;
}

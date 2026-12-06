# Write All and Read Full

Systems: short writes, EINTR, an RAII file, and replacing a file durably. About 15–20 minutes.

| Step | Ask for | Minutes |
| --- | --- | --- |
| 1 | Write every byte despite short writes | 0–5 |
| 2 | Retry interruptions, report other errors; `ReadFull` | 5–10 |
| 3 | An RAII file; replace a file durably | 10–18 |

Build and run: `clang++ -std=c++20 -pthread starter.cpp && ./a.out`. No output means every `assert` passed.

---

## Step 1 — Write every byte despite short writes (0–5 min)

**Send:**

> `write()` can write fewer bytes than you asked for, or be interrupted. Write a function that writes all of a buffer to a file descriptor, or reports why it couldn't. Make the test in `main()` pass, and add tests as you go.

The system call is passed in as a function, so tests can simulate short writes and interruptions.

**Starter file** (send with the prompt):

```cpp
#include <cassert>
#include <cerrno>
#include <functional>
#include <string>
#include <string_view>
#include <system_error>
#include <unistd.h>

// The system call is passed in, so the test can simulate a slow, interruptible device.
using WriteFn = std::function<ssize_t(int, const void*, size_t)>;

// TODO: write WriteAll(fd, data, write_fn = ::write): write every byte of data to fd,
// returning an error code if it can't. Assume ::write may write fewer bytes than asked.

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

  // Paste each later TEST block here, below END TEST 1.
}
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. What should happen to the bytes `write()` didn't take?
2. Call it again, in a loop, until nothing is left.
3. After each call, drop the written bytes from the front of `data` with `remove_prefix(n)`.

**Watch for**
- A single `write()` call.
  ```cpp
  ssize_t n = write_fn(fd, data.data(), data.size());  // ✗ one call; the rest is dropped
  if (n < 0) {
    return {errno, std::generic_category()};
  }
  return {};
  ```
- Treating a short write as an error.
  ```cpp
  if (n < static_cast<ssize_t>(data.size())) {
    return std::make_error_code(std::errc::io_error);  // ✗ a short write isn't a failure
  }
  ```

**Ask**
- **When does `write()` write less than you asked?**<br>Pipes and sockets whose buffer is nearly full, a disk that fills up mid-write, a signal arriving after some bytes were written, very large writes. On a regular local file it rarely happens, which is why the bug survives testing.
- **What about a non-blocking socket?**<br>`write` returns `EAGAIN` when it can't take more; wait for it to become writable (`poll` or `epoll`) instead of looping.

</details>

---

## Step 2 — Interruptions, errors, and the read side (5–10 min)

**Send:**

> Sometimes `write()` fails with `EINTR` because a signal arrived. Handle that, and report any other error. Then write `ReadFull`: read exactly `want` bytes unless the file ends first.

Expected shape: `std::error_code ReadFull(int fd, std::string& out, size_t want, const ReadFn& read_fn = ::read);` with `using ReadFn = std::function<ssize_t(int, void*, size_t)>;`

Tests to add:

```cpp
#include <algorithm>
#include <cstring>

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
  std::string_view src = "0123456789";
  ReadFn trickle = [&](int, void* p, size_t n) -> ssize_t {  // returns 4 bytes at a time
    size_t k = std::min({n, size_t(4), src.size()});
    std::memcpy(p, src.data(), k);
    src.remove_prefix(k);
    return static_cast<ssize_t>(k);
  };
  std::string got;
  assert(!ReadFull(-1, got, 8, trickle) && got == "01234567" &&
         "ReadFull() should keep reading until n bytes arrive");
  assert(!ReadFull(-1, got, 8, trickle) && got == "89" &&
         "ReadFull() should return a short read at end of file, not an error");
}
// END TEST 2
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. Which errors mean "try again" and which mean "give up"?
2. Only `EINTR` is retried; anything else returns `errno` straight away.
3. `ReadFull` is the same loop plus one case: `read()` returning `0` is end of file, so stop and return what you have.

**Watch for**
- Retrying every error forever: `EINTR` is the only one to retry here.
  ```cpp
  if (n < 0) {
    continue;  // ✗ ENOSPC loops forever
  }
  ```
- A read loop that spins on `0` at end of file.
  ```cpp
  while (got < want) {
    ssize_t n = read_fn(fd, out.data() + got, want - got);
    if (n < 0) {
      if (errno == EINTR) {
        continue;
      }
      return {errno, std::generic_category()};
    }
    got += n;  // ✗ n == 0 at end of file: never exits
  ```
- Losing `errno` by calling something else before reading it.
  ```cpp
  if (n < 0) {
    std::fprintf(stderr, "write failed\n");  // ✗ may overwrite errno
    return {errno, std::generic_category()};
  ```

</details>

---

## Step 3 — An RAII file, and replacing a file durably (10–18 min)

**Send:**

> Wrap a file descriptor in a class that closes it for you. Then use it to replace a file so readers see the old contents or the new, never half, even after a crash.

Expected shape:

```cpp
class File {  // move-only; closes in its destructor
 public:
  static File Open(const std::string& path, int flags, std::error_code& ec, mode_t mode = 0644);
  explicit operator bool() const;
  int fd() const;
  std::error_code Write(std::string_view d);
  std::error_code Sync();
  std::error_code Close();  // reports the error from close()
};
std::error_code WriteFileAtomically(const std::string& dir, const std::string& name,
                                    std::string_view data);
```

Test to add:

```cpp
#include <fcntl.h>
#include <sys/stat.h>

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
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. Who closes the descriptor on every early return? And what does a crash halfway through overwriting a file leave?
2. Own the fd in a move-only class; write the new contents beside the target, then swap the name over.
3. Temporary file, `fsync`, close, `rename` over the target, then `fsync` the directory.

**Watch for**
- Believing `write()` returning means the data is on disk.
  ```cpp
  if ((ec = f.Write(data)) || (ec = f.Close())) {
    return ec;  // ✗ no Sync(): still in page cache
  }
  ::rename(tmp.c_str(), final_path.c_str());
  ```
- A copyable `File`: two objects end up closing the same fd.
  ```cpp
  ~File() {
    if (fd_ >= 0) {
      ::close(fd_);
    }
  }               // copy not deleted
  File copy = f;  // ✗ compiles; both destructors close fd_
  ```
- Skipping the directory `fsync`, so the rename itself may not survive a crash.
  ```cpp
  if (::rename(tmp.c_str(), final_path.c_str()) != 0) {
    return {errno, std::generic_category()};
  }
  return {};  // ✗ directory not fsynced: rename may be lost
  ```

**Ask**
- **What does it mean that `write()` returned success?**<br>The data reached the kernel's page cache, not the disk. Durability needs `fsync`.
- **Why write to a temporary file and rename, instead of overwriting?**<br>A crash halfway through an overwrite leaves a mix of old and new bytes. `rename()` replaces the name atomically, so readers see one version or the other. `fsync` the file before the rename so the new contents are on disk, and `fsync` the directory after so the rename is.
- **`close()` returned `EINTR`. Retry it?**<br>Not on Linux: the descriptor is already freed, and a retry could close another thread's newly opened file.
- **Why can't the destructor report a `close()` error?**<br>Destructors can't usefully return or throw errors, so `Close()` exists for callers who need to check. The error from `close()` can mean an earlier write failed (e.g. on NFS).

</details>

---

## Solution

[`solution.cpp`](solution.cpp): `WriteAll`, `ReadFull`, the `File` class and `WriteFileAtomically`, all tested in its `main()`.

- **Step 1:** loop until `data` is empty, removing what each call wrote.
- **Step 2:** retry only `EINTR`, return other errors; `ReadFull` stops on `0` (end of file).
- **Step 3:** move-only `File` closing in its destructor, `Close()` reporting errors; write temp, `fsync`, `rename`, `fsync` the directory.

---

## What you may run into

- Ignoring return values: every call here can fail or do less than asked.

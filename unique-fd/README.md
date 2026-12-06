# Unique Fd

The rule of five: own a file descriptor, move-only, safe against self-move. About 10 minutes.

| Step | Ask for | Minutes |
| --- | --- | --- |
| 1 | Close the descriptor exactly once | 0–3 |
| 2 | Moves that transfer ownership | 3–7 |
| 3 | `release()` and `reset()` | 7–10 |
| Extra | `close()` fails: what does the destructor do? `unique_ptr` instead? | spare time |

Build and run: `clang++ -std=c++20 -pthread starter.cpp && ./a.out`. No output means every `assert` passed.

---

## Step 1 — Close the descriptor exactly once (0–3 min)

**Send:**

> Write a class that owns a Linux file descriptor and closes it exactly once. Make the test in `main()` pass, and add tests as you go.

**Starter file** (send with the prompt):

```cpp
#include <cassert>
#include <fcntl.h>
#include <type_traits>
#include <unistd.h>

// test helper: true while fd refers to an open file
static bool IsOpen(int fd) {
  return ::fcntl(fd, F_GETFD) != -1;
}

// TODO: write a class UniqueFd that owns a Linux file descriptor and closes it exactly once.
// get() returns the descriptor.

int main() {
  // TEST 1: close exactly once
  {
    int p[2];
    if (::pipe(p) != 0) {
      return 1;
    }
    {
      UniqueFd r(p[0]), w(p[1]);
      assert(r.get() == p[0] && IsOpen(p[0]) && "get() should return the owned descriptor");
    }
    assert(!IsOpen(p[0]) && !IsOpen(p[1]) && "the destructor should close the descriptor");
    static_assert(!std::is_copy_constructible_v<UniqueFd> && !std::is_copy_assignable_v<UniqueFd> &&
                  "copying should not compile: both copies would close the same descriptor");
  }
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. Where can the close go so that no caller can forget it?
2. In the destructor. Then: what does the compiler-generated copy constructor do with the `int`?
3. Close in the destructor if `fd_ >= 0`; `= delete` the copy constructor and copy assignment.

**Watch for**
- Allowing copies: both objects hold the same number, and both close it.
  ```cpp
  UniqueFd a(fd);
  UniqueFd b = a;  // ✗ compiles: a and b each close fd
  ```

**Ask**
- **Why is closing twice worse than an error?**<br>After the first close the number is free. Another thread may open a file and be given the same number, and the second close closes that file instead.

</details>

---

## Step 2 — Moves (3–7 min)

**Send:**

> I want to return a `UniqueFd` from a function and keep them in a `std::vector`. Make it movable.

Expected shape: a default constructor that owns nothing, `noexcept` move constructor and move assignment, `explicit operator bool`.

Test to add:

```cpp
#include <utility>

// TEST 2: moves
{
  int p[2];
  if (::pipe(p) != 0) {
    return 1;
  }
  int r = p[0], w = p[1];
  {
    UniqueFd a(r), b(w);
    UniqueFd c = std::move(a);
    assert(!a && c.get() == r && "a move should transfer ownership and leave the source empty");
    UniqueFd& alias = c;
    c = std::move(alias);
    assert(c.get() == r && IsOpen(r) && "self-move assignment should keep the descriptor open");
    b = std::move(c);
    assert(!IsOpen(w) && IsOpen(r) && b.get() == r &&
           "move assignment should close the old descriptor and take the new one");
  }
  assert(!IsOpen(r) && "the descriptor should be closed once, when its last owner goes");
  UniqueFd empty;
  assert(!empty && "a default-constructed UniqueFd should own nothing");
  static_assert(std::is_nothrow_move_constructible_v<UniqueFd> &&
                std::is_nothrow_move_assignable_v<UniqueFd> && "moves should be noexcept");
}
// END TEST 2
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. After a move, which object owns the descriptor, and what must the other one hold so its destructor does nothing?
2. The source holds `-1`: `std::exchange(o.fd_, -1)`.
3. Move assignment closes what it owns, then takes the other's; but check `this != &o` first.

**Watch for**
- A defaulted move: it copies the `int`, so the source still owns it.
  ```cpp
  UniqueFd(UniqueFd&&) noexcept = default;  // ✗ both objects close fd
  ```
- Self-move assignment (`a = std::move(a)`) closing its own descriptor.
  ```cpp
  UniqueFd& operator=(UniqueFd&& o) noexcept {
    ::close(fd_);  // ✗ when o is *this, closes the fd we are about to keep
    fd_ = std::exchange(o.fd_, -1);
  ```
- Moves not marked `noexcept`.
  ```cpp
  UniqueFd(UniqueFd&& o) : fd_(std::exchange(o.fd_, -1)) {}  // ✗ std::vector can't rely on it
  ```

**Ask**
- **Why mark the moves `noexcept`?**<br>When `std::vector` grows it moves elements only if the move can't throw; otherwise it copies a copyable type, and for a move-only one it gives up the guarantee that a failed `push_back` leaves the vector unchanged. Moving an `int` can't fail, so say so.
- **Who writes `a = std::move(a)`?**<br>Rarely anyone directly; it happens through aliases, such as swapping an element with itself or `v[i] = std::move(v[j])` with `i == j`.

</details>

---

## Step 3 — `release()` and `reset()` (7–10 min)

**Send:**

> Hand the descriptor to a C library that will close it itself, and let an object switch to a different descriptor.

Expected shape: `int release() noexcept` gives up ownership without closing; `void reset(int fd = -1) noexcept` closes the old descriptor and owns `fd`.

Test to add:

```cpp
// TEST 3: release() and reset()
{
  int p[2];
  if (::pipe(p) != 0) {
    return 1;
  }
  int r = p[0], w = p[1];
  UniqueFd a(r);
  int raw = a.release();
  assert(raw == r && !a && IsOpen(r) && "release() should hand back the fd without closing it");
  a.reset(raw);
  assert(a.get() == r && "reset(fd) should take ownership of fd");
  a.reset(w);
  assert(!IsOpen(r) && a.get() == w && "reset(fd) should close the old descriptor first");
  a.reset();
  assert(!a && !IsOpen(w) && "reset() should close the descriptor and leave nothing owned");
}
// END TEST 3
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. After `release()`, what must the object hold, and what does the caller get back?
2. `release()` is `std::exchange(fd_, -1)`, with no close.
3. `reset(fd)` closes the old descriptor if there is one, then stores `fd`. Now the destructor is `reset()` and move assignment is `reset(o.release())`.

**Watch for**
- A `release()` that closes.
  ```cpp
  int release() noexcept {
    int fd = fd_;
    reset();  // ✗ closes the fd the caller now owns
    return fd;
  ```

**Ask**
- **What do the destructor and move assignment look like now?**<br>The destructor is `reset()`; move assignment is `reset(o.release())` behind the self-move check. One function does all the closing.

</details>

---

## Extra — `close()` errors, and `unique_ptr`

**Send:**

> `close()` can return an error. What should the destructor do with it? And could you have used `unique_ptr` instead of writing this class?

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. Can a destructor report an error by throwing?
2. No: it can log. Callers who care need a way to close explicitly and see the result.
3. A member `close()` that returns the error and leaves the object empty; the destructor handles only what's left, and logs.

**Watch for**
- Retrying `close()` on `EINTR`.
  ```cpp
  while (::close(fd_) == -1 && errno == EINTR) {  // ✗ on Linux the number is already free
  }
  ```
- Throwing from the destructor.
  ```cpp
  if (::close(fd_) == -1) {
    throw std::system_error(errno, std::generic_category());  // ✗ destructors are noexcept: std::terminate
  }
  ```

**Ask**
- **`close()` fails with `EINTR`. Do you retry?**<br>Not on Linux. Linux frees the descriptor number before anything can fail, so after `close()` returns `EINTR` the number is already free. Another thread may have opened a file and been given it, and a retry would close that file instead: a rare, hard-to-find bug. Other systems behaved differently, which is why POSIX left it unclear. Separately, `close()` can report an earlier write error (`EIO`, especially on NFS), which is why code that needs durability calls `fsync` before `close`.
- **So what should the destructor do with a `close()` error?**<br>Log it; never retry or throw. Offer an explicit `close()` that returns the error for callers who need it.
- **Can you use `unique_ptr` instead?**<br>Yes for a `FILE*`, with a custom deleter: `std::unique_ptr<FILE, decltype(&fclose)>`. Awkward for an `int` descriptor, because `unique_ptr` expects a pointer type.

</details>

---

## Solution

[`solution.cpp`](solution.cpp): one class per step (`UniqueFdA`, `UniqueFdB`, `UniqueFd`), all tested in its `main()`.

- **Step 1:** close in the destructor if `fd_ >= 0`; copy constructor and copy assignment deleted.
- **Step 2:** `noexcept` moves that leave the source holding `-1`; move assignment checks for self-move before closing.
- **Step 3:** `release()` is `std::exchange(fd_, -1)`; `reset(fd)` closes, then stores; the destructor and move assignment are built on them.
- **Extra:** an explicit `close()` that returns the error; the destructor logs (not in `solution.cpp`).

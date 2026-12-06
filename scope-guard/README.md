# Scope Guard

RAII beyond memory: run cleanup however a scope ends, move-only types, `noexcept` destructors. About 10 minutes.

| Step | Ask for | Minutes |
| --- | --- | --- |
| 1 | Run a piece of code when the scope ends, however it ends | 0–4 |
| 2 | `dismiss()` for the success path; moving a guard | 4–7 |
| 3 | Run only when an exception leaves the scope | 7–10 |
| Extra | The cleanup itself fails; where you'd use this | spare time |

Build and run: `clang++ -std=c++20 -pthread starter.cpp && ./a.out`. No output means every `assert` passed.

---

## Step 1 — Run a piece of code when the scope ends, however it ends (0–4 min)

**Send:**

> Write something that runs a piece of code when the current scope ends, however it ends: normally, by `return`, or by an exception. Example use: rolling back a half-written file. Make the test in `main()` pass, and add tests as you go.

**Starter file** (send with the prompt):

```cpp
#include <cassert>
#include <stdexcept>

// TODO: write a class ScopeGuard that takes a piece of code (a lambda) and runs it when the
// current scope ends, however it ends.

int main() {
  // TEST 1: run code at scope exit
  {
    int n = 0;
    {
      ScopeGuard g([&] { ++n; });
    }
    assert(n == 1 && "the action should run when the scope ends");
    try {
      ScopeGuard g([&] { ++n; });
      throw std::runtime_error("write failed");
    } catch (const std::runtime_error&) {
    }
    assert(n == 2 && "the action should run when an exception leaves the scope");
  }
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. What in C++ runs automatically however a scope is left, including during an exception?
2. A local object's destructor. Store the code in an object and call it from the destructor.
3. A class template over the callable's type: the constructor stores `F f`, the destructor calls `f_()`. Class template argument deduction lets you write `ScopeGuard g([&] { ... });`.

**Watch for**
- Calling the cleanup at the end of the block instead of from a destructor.
  ```cpp
  write_file();
  rollback();  // ✗ skipped when write_file() throws
  ```
- Storing the callable by reference.
  ```cpp
  const F& f_;  // ✗ dangles: the lambda passed in is a temporary
  ```

**Ask**
- **Why a template parameter for the callable rather than `std::function<void()>`?**<br>The template stores the lambda as it is, with no allocation and a direct call; `std::function` works, but may allocate and calls through a pointer.

</details>

---

## Step 2 — Dismiss, and moving a guard (4–7 min)

**Send:**

> Most of the time the write succeeds and the rollback must not run. Add a way to say "done, don't run it". Then make it safe to hand a guard to other code: the action must never run twice.

Expected shape: `void dismiss() noexcept`. Copying a guard doesn't compile; moving one leaves the source inactive.

Test to add:

```cpp
#include <type_traits>
#include <utility>

// TEST 2: dismiss, and moving a guard
{
  int n = 0;
  {
    ScopeGuard g([&] { ++n; });
    g.dismiss();
  }
  assert(n == 0 && "dismiss() should stop the action from running");
  {
    ScopeGuard a([&] { ++n; });
    ScopeGuard b = std::move(a);
  }
  assert(n == 1 && "a moved-from guard should not run the action");
  auto action = [&] { ++n; };
  static_assert(!std::is_copy_constructible_v<ScopeGuard<decltype(action)>> &&
                "copying a guard should not compile: the action would run twice");
}
// END TEST 2
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. What does the destructor need to know to decide whether to run the action?
2. An `active_` flag: `dismiss()` clears it. What happens to the flag when a guard is copied, or moved?
3. Delete the copy constructor; the move constructor takes the callable and clears the source's flag with `std::exchange(o.active_, false)`.

**Watch for**
- A copyable guard: two objects, two runs.
  ```cpp
  ScopeGuard(const ScopeGuard&) = default;  // ✗ the copy runs the action again
  ```
- A move that leaves the source active.
  ```cpp
  ScopeGuard(ScopeGuard&& o) noexcept : f_(std::move(o.f_)) {}  // ✗ o still runs its (moved-from) action
  ```

**Ask**
- **Why must a move deactivate the source?**<br>Both objects are destroyed. If the moved-from one is still active, it calls a moved-from callable: the action runs twice, or something undefined runs once.
- **Why is move assignment deleted?**<br>Assigning onto an active guard would have to run or drop its own action first, and neither is obviously right; nobody needs it.

</details>

---

## Step 3 — Roll back only on an exception (7–10 min)

**Send:**

> Write a variant that runs only if the scope is left because of an exception.

Expected shape: `template <class F> class ScopeFail`, used like `ScopeGuard`.

Test to add:

```cpp
// TEST 3: roll back only on an exception
{
  int rollbacks = 0;
  {
    ScopeFail f([&] { ++rollbacks; });
  }
  assert(rollbacks == 0 && "ScopeFail should not run when the scope ends normally");
  try {
    ScopeFail f([&] { ++rollbacks; });
    throw std::runtime_error("write failed");
  } catch (const std::runtime_error&) {
  }
  assert(rollbacks == 1 && "ScopeFail should run when an exception leaves the scope");
  struct Cleanup {
    int* rollbacks;
    ~Cleanup() {
      ScopeFail f([this] { ++*rollbacks; });  // this scope ends normally
    }
  };
  try {
    Cleanup c{&rollbacks};
    throw std::runtime_error("write failed");
  } catch (const std::runtime_error&) {
  }
  assert(rollbacks == 1 &&
         "a ScopeFail made during unwinding should not run when its own scope ends normally");
}
// END TEST 3
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. Inside a destructor, how can you tell whether the stack is being unwound by an exception?
2. `std::uncaught_exceptions()` returns how many exceptions are in flight right now.
3. Record it in the constructor; in the destructor, run the action only if the number has grown.

**Watch for**
- Checking only whether any exception is in flight.
  ```cpp
  ~ScopeFail() {
    if (std::uncaught_exceptions() > 0) {  // ✗ also true for a guard made inside a destructor during unwinding
      f_();
  ```

**Ask**
- **Why compare with the count at construction, not with zero?**<br>A destructor that runs during unwinding may create its own guard and finish normally. One exception is in flight the whole time, so only a count that has grown means "this scope is being left by an exception".

</details>

---

## Extra — The cleanup fails; where you'd use this

**Send:**

> What if the rollback itself fails and throws? And where would you use a guard like this?

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. What is a destructor's exception specification when you don't write one?
2. Destructors are `noexcept`: an exception escaping one calls `std::terminate`.
3. Catch inside the destructor and log, or require a `noexcept` action: `static_assert(std::is_nothrow_invocable_v<F&>)`.

**Watch for**
- Marking the destructor `noexcept(false)` so the action can throw.
  ```cpp
  ~ScopeGuard() noexcept(false) {  // ✗ throwing during unwinding still calls std::terminate
    f_();
  }
  ```

**Ask**
- **What if the rollback itself fails?**<br>It can't throw out of a destructor. Log it, or report it some other way; callers that need the error can run the rollback explicitly and `dismiss()` the guard.
- **Where would you use this?**<br>Deleting a temp file if publishing fails, releasing a lock, restoring a setting changed for the duration of a function.

</details>

---

## Solution

[`solution.cpp`](solution.cpp): `ScopeGuard` for steps 1 and 2, and `ScopeFail` for step 3, all tested in its `main()`.

- **Step 1:** a class template storing the callable by value and calling it in the destructor.
- **Step 2:** an `active_` flag cleared by `dismiss()`; copies deleted; the move constructor clears the source's flag with `std::exchange`.
- **Step 3:** `std::uncaught_exceptions()` recorded at construction, compared in the destructor.
- **Extra:** catch and log in the destructor, or require a `noexcept` action (not in `solution.cpp`).

# Singleton

Statics: one object built on first use, safe from any thread, and the static initialisation order problem. About 5–10 minutes.

| Step | Ask for | Minutes |
| --- | --- | --- |
| 1 | One `Registry`, built the first time it's used | 0–3 |
| 2 | Many threads making the first call at once | 3–5 |
| 3 | Globals across files, destruction order, why singletons are disliked (discussion only) | 5–8 |

Build and run: `clang++ -std=c++20 -pthread starter.cpp && ./a.out`. No output means every `assert` passed.

---

## Step 1 — One `Registry`, built the first time it's used (0–3 min)

**Send:**

> We need exactly one `Registry`, created the first time someone uses it. Make the test in `main()` pass, and add tests as you go.

**Starter file** (send with the prompt):

```cpp
#include <atomic>
#include <cassert>
#include <type_traits>

std::atomic<int> constructed{0};  // lets the tests count how many Registry objects get built

// TODO: write a class Registry with exactly one instance, returned by Registry::instance() and
// built the first time instance() is called. Its constructor adds 1 to `constructed`.
// Nothing else can create or copy a Registry.

int main() {
  // TEST 1: one Registry, built on first use
  {
    assert(constructed == 0 &&
           "the Registry should not be built before instance() is first called");
    Registry& a = Registry::instance();
    Registry& b = Registry::instance();
    assert(&a == &b && constructed == 1 &&
           "instance() should build one Registry and return it every time");
    static_assert(!std::is_copy_constructible_v<Registry>, "a Registry should not be copyable");
    static_assert(!std::is_copy_assignable_v<Registry>, "a Registry should not be copyable");
    static_assert(!std::is_default_constructible_v<Registry>,
                  "only instance() should create a Registry");
  }
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. Where can a class keep one object that exists until the program ends, but isn't built until it's needed?
2. A function-local static is built the first time its function runs.
3. `static Registry& instance() { static Registry r; return r; }`, a private constructor, and the copy operations deleted.

**Watch for**
- A global object instead: it's built before `main()`, not on first use.
  ```cpp
  Registry g_registry;  // ✗ built at startup, whether or not anyone uses it
  ```
- Returning by value, which copies the one instance.
  ```cpp
  static Registry instance() {  // ✗ every caller gets its own copy
  ```
- Forgetting to delete copying.
  ```cpp
  Registry r = Registry::instance();  // ✗ compiles: now there are two
  ```

**Ask**
- **Where is the `Registry` stored, and when is it destroyed?**<br>In static storage, built on the first call to `instance()` and destroyed at program exit.

</details>

---

## Step 2 — Many threads (3–5 min)

**Send:**

> It must be safe to call `instance()` from any thread, including when several threads make the first call at the same time.

Replace the step 1 test with this one: the threads have to make the very first call to `instance()`, so the step 1 test can't run before it. It repeats the step 1 checks.

```cpp
#include <thread>
#include <vector>

// TEST 2: many threads
{
  assert(constructed == 0 &&
         "the Registry should not be built before instance() is first called");
  // 16 threads make the first call at the same time
  std::vector<Registry*> seen(16);
  {
    std::vector<std::jthread> ts;
    for (int i = 0; i < 16; ++i) {
      ts.emplace_back([&seen, i] { seen[i] = &Registry::instance(); });
    }
  }  // all joined
  for (auto* p : seen) {
    assert(p == seen[0] && "every thread should get the same Registry");
  }
  assert(constructed == 1 &&
         "instance() should build one Registry even when many threads call it at once");
  static_assert(!std::is_copy_constructible_v<Registry>, "a Registry should not be copyable");
  static_assert(!std::is_copy_assignable_v<Registry>, "a Registry should not be copyable");
  static_assert(!std::is_default_constructible_v<Registry>,
                "only instance() should create a Registry");
}
// END TEST 2
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. Two threads find "not built yet" at the same moment. What happens next?
2. Since C++11, the language already makes one kind of lazy initialisation thread-safe.
3. A function-local static: exactly one thread runs its initialiser and the others wait.

**Watch for**
- A lazily created pointer with no synchronisation: two threads can both build one.
  ```cpp
  if (!instance_) {
    instance_ = new Registry;  // ✗ two threads can both get here
  }
  ```
- Double-checked locking with a plain pointer: the first check races with the write.
  ```cpp
  if (!instance_) {  // ✗ unsynchronised read of a pointer another thread writes
    std::lock_guard lk(m_);
    if (!instance_) {
      instance_ = new Registry;
  ```

**Other solutions that are fine**
- Double-checked locking with an atomic pointer and a mutex: correct, but more code than a function-local static that already does it.

**Ask**
- **Why is the function-local static thread-safe?**<br>Since C++11 the compiler adds a guard around its initialisation, so exactly one thread runs it and the others wait ("magic statics").

</details>

---

## Step 3 — Globals across files, and destruction order (discussion only) (5–8 min)

**Send:**

> A global in `a.cpp` uses a global in `b.cpp` from its constructor. What can happen? What about at exit? And why do people dislike singletons?

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. In what order are globals in two different `.cpp` files constructed?
2. If that order is unspecified, what does the constructor in `a.cpp` see when it touches the global in `b.cpp`?
3. At exit, statics are destroyed in reverse order of construction. What if a later destructor uses one that's already gone?

**Watch for**
- Writing code for these questions: they're discussion only.
- Not seeing the problem with a global used from another file's global.
  ```cpp
  // b.cpp
  Registry g_registry;
  // a.cpp
  extern Registry g_registry;
  Logger g_logger(g_registry);  // ✗ g_registry may not be constructed yet
  ```

**Ask**
- **A global in `a.cpp` uses a global in `b.cpp` from its constructor. What can happen?**<br>The static initialisation order fiasco: the order across files is unspecified, so it may use an object that hasn't been constructed. A function-local static fixes it, because it's built on first use.
- **What about destruction order at exit?**<br>Statics are destroyed in reverse order of construction, so a later destructor may use one that's already gone.
- **Why do people dislike singletons?**<br>Hidden global state, hard to test, and hard to replace with a mock. Better to pass dependencies in.

</details>

---

## Solution

[`solution.cpp`](solution.cpp): `step1` and `step2` namespaces, one `Registry` each, all tested in its `main()`.

- **Step 1:** a private constructor, copying deleted, and `instance()` that builds the object on the first call (a lazily created pointer, fine on one thread).
- **Step 2:** `instance()` returns a function-local static, which C++11 initialises exactly once even when many threads call it.
- **Step 3:** discussion only (not in `solution.cpp`).

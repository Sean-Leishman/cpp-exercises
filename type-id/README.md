# TypeId

Templates and statics: a small number per type, assigned on first use, safe from any thread. About 5 minutes.

| Step | Ask for | Minutes |
| --- | --- | --- |
| 1 | `TypeId<T>()`: a small number per type, no RTTI | 0–3 |
| 2 | Many threads asking at once | 3–5 |
| Extra | `typeid` and `std::type_index`; shared libraries (discussion only) | spare time |

Build and run: `clang++ -std=c++20 -pthread starter.cpp && ./a.out`. No output means every `assert` passed.

---

## Step 1 — `TypeId<T>()`: a small number per type, no RTTI (0–3 min)

**Send:**

> Give every type a small unique integer, assigned the first time it's asked for, with no RTTI. Make the test in `main()` pass, and add tests as you go.

**Starter file** (send with the prompt):

```cpp
#include <cassert>
#include <cstddef>

// TODO: write a function template TypeId<T>() that returns a std::size_t.
// The first type asked for gets 0, the next new type gets 1, and so on; the same type always
// gets the same number. No RTTI (no typeid).

int main() {
  // TEST 1: a number per type
  {
    struct Price {};
    struct Volume {};
    std::size_t price = TypeId<Price>();
    std::size_t volume = TypeId<Volume>();
    assert(price == 0 && volume == 1 &&
           "TypeId<T>() should number types 0, 1, 2... in order of first use");
    assert(TypeId<Price>() == price && TypeId<Volume>() == volume &&
           "TypeId<T>() should return the same number for the same type every time");
    assert(TypeId<int>() == 2 && TypeId<const int>() == 3 &&
           "int and const int are different types and should get different numbers");
  }
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. `TypeId<Price>` and `TypeId<Volume>` are two different functions. What can each one keep that the other can't see?
2. A function-local static is created once, the first time its function runs, and every instantiation of a template gets its own.
3. A shared counter hands out the next number; `TypeId<T>()` stores it in `static const std::size_t id = NextTypeId();`.

**Watch for**
- Incrementing the counter on every call instead of once per type.
  ```cpp
  template <class T>
  std::size_t TypeId() {
    return next++;  // ✗ a new number every call, not one per type
  }
  ```
- Assuming the numbers are stable between runs and storing them.
  ```cpp
  file << TypeId<Price>();  // ✗ the number depends on which type was asked for first
  ```

**Ask**
- **Are the numbers the same on every run?**<br>No. They depend on the order of first use, so they can change between runs or builds. Never store them on disk or send them over the network.

</details>

---

## Step 2 — Many threads (3–5 min)

**Send:**

> Many threads call `TypeId` at the same time, for types nobody has asked for yet. Is it still correct?

Test to add:

```cpp
#include <thread>
#include <vector>

// TEST 2: many threads
{
  struct Bid {};
  struct Ask {};
  // 8 threads ask for two new types at the same time, half of them in each order
  std::vector<std::size_t> bid(8), ask(8);
  {
    std::vector<std::jthread> ts;
    for (int i = 0; i < 8; ++i) {
      ts.emplace_back([&, i] {
        if (i % 2 == 0) {
          bid[i] = TypeId<Bid>();
          ask[i] = TypeId<Ask>();
        } else {
          ask[i] = TypeId<Ask>();
          bid[i] = TypeId<Bid>();
        }
      });
    }
  }  // all joined
  for (int i = 0; i < 8; ++i) {
    assert(bid[i] == bid[0] && ask[i] == ask[0] &&
           "every thread should get the same number for a type");
  }
  assert(bid[0] != ask[0] &&
         "two types first asked for at the same time should get different numbers");
}
// END TEST 2
```

This test can pass even with a plain `int` counter: common standard libraries guard every first-time static initialisation with one shared lock, which hides the race. The counter is still a data race by the standard, so read the code, not just the result.

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. Two threads first ask for two different types at the same moment. Which piece of data do they both touch?
2. The function-local static `id` is initialised safely; the shared counter is not.
3. Make the counter a `std::atomic<std::size_t>` and take the next number with `fetch_add`.

**Watch for**
- A plain integer counter: two types first used at once can get the same number.
  ```cpp
  static std::size_t next = 0;
  return next++;  // ✗ data race when two new types are asked for at once
  ```

**Ask**
- **Why is initialising the function-local static thread-safe?**<br>Since C++11 the compiler adds a guard so exactly one thread runs the initialiser and the others wait for it ("magic statics").
- **Which memory order does the counter need?**<br>Relaxed: each type only needs a different number, and the guard on `id` already publishes it to other threads.

</details>

---

## Extra — Other ways, and shared libraries (discussion only)

**Send:**

> How does this compare with `typeid` and `std::type_index`? And what breaks when the program loads shared libraries?

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. What do `typeid` and `std::type_index` need from the compiler, and what do they give you back?
2. Can a `std::type_index` be used as a position in an array?
3. Each shared library is linked separately. How many copies of a function-local static can a program end up with?

**Watch for**
- Writing code for these questions: they're discussion only.

**Ask**
- **How does this compare with `typeid` and `std::type_index`?**<br>Those need RTTI and aren't small dense integers, so they can't index into an array; they need a hash map instead.
- **What breaks with shared libraries?**<br>Each `.so` can end up with its own copy of the static, so one type gets two different numbers.

</details>

---

## Solution

[`solution.cpp`](solution.cpp): `step1` and `step2` namespaces, one version of `TypeId` each, all tested in its `main()`.

- **Step 1:** a function-local static per instantiation, filled once from a shared counter.
- **Step 2:** the counter becomes `std::atomic` with `fetch_add`; the function-local static is already initialised safely.
- **Extra:** discussion only (not in `solution.cpp`).

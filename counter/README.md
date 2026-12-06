# Counter

Static members and object lifetimes: count every live object exactly. About 10 minutes.

| Step | Ask for | Minutes |
| --- | --- | --- |
| 1 | `count()`: how many objects exist right now | 0–4 |
| 2 | Make it thread-safe | 4–7 |
| 3 | A separate count for each type, without writing it twice | 7–10 |
| Extra | Without C++17: where does the count live? | spare time |

Build and run: `clang++ -std=c++20 -pthread starter.cpp && ./a.out`. No output means every `assert` passed.

---

## Step 1 — `count()`: how many objects exist right now (0–4 min)

**Send:**

> Write a class that always knows how many of its objects currently exist. Make the test in `main()` pass, and add tests as you go.

**Starter file** (send with the prompt):

```cpp
#include <cassert>
#include <utility>
#include <vector>

// TODO: write a class Counter that always knows how many of its objects currently exist.
// The static count() returns that number.

int main() {
  // TEST 1: count live objects
  {
    {
      Counter a;
      Counter b = a;
      Counter c = std::move(b);
      assert(Counter::count() == 3 && "copies and moves should each count as a live object");
      std::vector<Counter> v(10);
      v.push_back(a);  // reallocation copies, then destroys the old elements
      assert(Counter::count() == 14 && "count() should stay exact when a vector reallocates");
      b = c;
      assert(Counter::count() == 14 && "assignment should not change count()");
    }
    assert(Counter::count() == 0 && "count() should return to 0 once every object is destroyed");
  }
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. Where can a number live that every object shares, but no single object owns?
2. A static member, raised when an object is born and lowered when it dies.
3. Which functions create an object? Every constructor, including the copy constructor, must increment; only the destructor decrements.

**Watch for**
- Forgetting the copy constructor: the compiler-generated one doesn't increment, so the count drifts and can go negative.
  ```cpp
  Counter() {
    ++count_;
  }  // ✗ copies use the implicit copy constructor, which never increments
  ```
- Changing the count in `operator=`: assignment doesn't create an object.
  ```cpp
  Counter& operator=(const Counter&) {
    ++count_;  // ✗ no new object exists
    return *this;
  }
  ```
- A move constructor that doesn't count.
  ```cpp
  Counter(Counter&&) noexcept {}  // ✗ the new object is never counted
  ```

**Ask**
- **Why does the `vector` test catch a missing copy constructor?**<br>Growing the vector copies every element into new storage, then destroys the old ones: each destruction decrements for a copy that never incremented.

</details>

---

## Step 2 — Thread-safe (4–7 min)

**Send:**

> Objects are created and destroyed on many threads at once. Make the count exact.

Test to add:

```cpp
#include <thread>

// TEST 2: thread-safe
{
  std::vector<std::vector<Counter>> kept(4);
  std::vector<std::thread> threads;
  for (int t = 0; t < 4; ++t) {
    threads.emplace_back([&kept, t] {
      for (int i = 0; i < 100000; ++i) {
        Counter a;
        Counter b = a;
      }
      kept[t].resize(1000);
    });
  }
  for (auto& th : threads) {
    th.join();
  }
  assert(Counter::count() == 4000 &&
         "count() should be exact when threads create and destroy objects at once");
  kept.clear();
  assert(Counter::count() == 0 && "count() should return to 0 once every object is destroyed");
}
// END TEST 2
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. What happens when two threads run `++count_` on the same `int` at the same moment?
2. `++` is a read, an add and a write; both threads can read the old value, and one increment is lost.
3. `std::atomic<int>`, with `fetch_add` and `fetch_sub`.

**Watch for**
- `volatile` instead of atomic.
  ```cpp
  inline static volatile int count_ = 0;  // ✗ not atomic: increments still get lost
  ```
- A separate load and store on the atomic.
  ```cpp
  count_.store(count_.load() + 1);  // ✗ two threads can read the same value
  ```

**Ask**
- **Which memory order does the count need?**<br>Relaxed is enough: no other data is published through the counter, only the count itself must be exact.

</details>

---

## Step 3 — A separate count per type (7–10 min)

**Send:**

> I want a separate count for `Order` and for `Trade`, without writing the counting code twice.

Expected shape: `template <class T> class Counted` with `static int alive()`, used as `struct Order : Counted<Order> {};`.

Test to add:

```cpp
// TEST 3: a separate count per type
{
  struct Order : Counted<Order> {};
  struct Trade : Counted<Trade> {};
  {
    Order o1, o2;
    Trade t;
    Order o3 = std::move(o1);  // o1 still exists until its destructor runs
    assert(Order::alive() == 3 && Trade::alive() == 1 &&
           "each type should have its own count, and a moved-from object still counts");
  }
  assert(Order::alive() == 0 && Trade::alive() == 0 &&
         "alive() should return to 0 once every object is destroyed");
}
// END TEST 3
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. A static member of a class template exists once per instantiation. How could each class get its own instantiation?
2. Make the counting class a template, and have each class pass itself as the argument.
3. `template <class T> class Counted` holding the step 2 counting; `struct Order : Counted<Order> {};` (the curiously recurring template pattern, CRTP).

**Watch for**
- A plain base class: one count shared by every type that derives from it.
  ```cpp
  struct Counted { /* ... */ };
  struct Order : Counted {};  // ✗ Order and Trade share one count
  struct Trade : Counted {};
  ```
- A defaulted copy or move constructor in the base: it doesn't count either.
  ```cpp
  Counted(const Counted&) = default;  // ✗ copies of Order are never counted
  ```
- Public constructors in the base.
  ```cpp
  template <class T>
  class Counted {
   public:
    Counted() {  // ✗ a bare Counted<Order> can be made, and counts as an Order
  ```

**Ask**
- **Does a moved-from object count?**<br>Yes. It still exists until its destructor runs, so the move constructor must count too.
- **Why are the base's constructors protected?**<br>So `Counted<T>` can only be used as a base class.

</details>

---

## Extra — Without C++17

**Send:**

> Your compiler only supports C++14. Where does the storage for `count_` live?

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. Before C++17, a static data member declared in the class is only a declaration.
2. Something has to define it, once for the whole program.
3. `int Counter::count_ = 0;` in exactly one .cpp file.

**Watch for**
- The definition in the header.
  ```cpp
  // counter.h
  int Counter::count_ = 0;  // ✗ defined in every .cpp that includes it: duplicate symbol
  ```

**Ask**
- **What does `inline` on a static member change?**<br>The declaration in the class becomes a definition that may appear in every .cpp file; the linker keeps one copy.

</details>

---

## Solution

[`solution.cpp`](solution.cpp): one class per step (`CounterA`, `CounterB`, `Counted`), all tested in its `main()`.

- **Step 1:** an `inline static int`, incremented in the default and copy constructors and decremented in the destructor; assignment leaves it alone.
- **Step 2:** a `std::atomic<int>` with relaxed `fetch_add` and `fetch_sub`.
- **Step 3:** `Counted<T>` with protected constructors, counting copies and moves too; each `Counted<Order>`, `Counted<Trade>` has its own static.
- **Extra:** `int Counter::count_ = 0;` in one .cpp file (not in `solution.cpp`).

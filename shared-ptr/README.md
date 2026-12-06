# Mini Shared Pointer

Ownership: a reference count, the rule of five, atomics and memory ordering. About 10 minutes.

| Step | Ask for | Minutes |
| --- | --- | --- |
| 1 | Copying shares ownership; the last copy deletes the object | 0–4 |
| 2 | Assignment, self-assignment and moves | 4–7 |
| 3 | Copies made and destroyed on many threads | 7–10 |
| Extra | `weak_ptr`, `make_shared`, is `shared_ptr` thread-safe (discussion only) | spare time |

Build and run: `clang++ -std=c++20 -pthread starter.cpp && ./a.out`. No output means every `assert` passed.

---

## Step 1 — Copying shares ownership; the last copy deletes the object (0–4 min)

**Send:**

> Write a simple `shared_ptr`: copying shares ownership, and the object is deleted when the last copy goes away. Make the test in `main()` pass, and add tests as you go.

**Starter file** (send with the prompt):

```cpp
#include <atomic>
#include <cassert>

struct Tracked {  // counts live objects, so the tests can see when one is deleted
  static inline std::atomic<int> alive{0};
  int v;
  explicit Tracked(int x) : v(x) {
    ++alive;
  }
  ~Tracked() {
    --alive;
  }
};

// TODO: write a class template SharedPtr<T> that owns a T* made with new.
// Copying a SharedPtr shares the object; the object is deleted when the last copy goes away.
// get(), operator*, operator-> and use_count() (how many SharedPtrs share it; 0 when empty).

int main() {
  // TEST 1: copying shares ownership
  {
    {
      SharedPtr<Tracked> a(new Tracked(7));
      assert(a.use_count() == 1 && a->v == 7 && (*a).v == 7 &&
             "a new SharedPtr should own its object alone");
      {
        SharedPtr<Tracked> b = a;
        assert(a.use_count() == 2 && b.use_count() == 2 && b.get() == a.get() &&
               "copying should share the object");
      }
      assert(a.use_count() == 1 && Tracked::alive == 1 &&
             "destroying a copy should not delete the object");
    }
    assert(Tracked::alive == 0 && "the last copy going away should delete the object");
    SharedPtr<Tracked> empty;
    assert(!empty.get() && empty.use_count() == 0 && "a default SharedPtr should be empty");
  }
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. Every copy needs to know how many copies exist. Where can a number live so that all of them see the same one?
2. A pointer to the object plus a pointer to a count on the heap, shared by every copy.
3. The copy constructor increments the count; the destructor decrements it and deletes the object, and the count, when it reaches 0.

**Watch for**
- The count stored inside each `SharedPtr` rather than shared on the heap.
  ```cpp
  T* ptr_;
  long count_;  // ✗ each copy has its own count
  ```
- No copy constructor: the default one copies the pointers without counting.
  ```cpp
  SharedPtr<Tracked> b = a;  // ✗ with the default copy, both delete the object
  ```
- Forgetting to delete the count as well as the object.
  ```cpp
  if (--*cnt_ == 0) {
    delete ptr_;  // ✗ cnt_ leaks
  }
  ```

**Ask**
- **Why must the count live on the heap?**<br>Every copy has to read and change the same number, and it has to outlive whichever copy made it.

</details>

---

## Step 2 — Assignment and moves (4–7 min)

**Send:**

> Now `b = a`, `b = b`, and moving from one `SharedPtr` into another must all work.

Test to add:

```cpp
#include <utility>

// TEST 2: assignment and moves
{
  {
    SharedPtr<Tracked> a(new Tracked(7));
    SharedPtr<Tracked> b(new Tracked(8));
    b = a;
    assert(Tracked::alive == 1 && a.use_count() == 2 && b->v == 7 &&
           "assignment should release the old object and share the new one");
    SharedPtr<Tracked>& alias = b;
    b = alias;  // self-assignment
    assert(a.use_count() == 2 && b->v == 7 && "self-assignment should change nothing");
    SharedPtr<Tracked> c = std::move(b);
    assert(!b.get() && c->v == 7 && a.use_count() == 2 &&
           "a move should transfer ownership without changing the count");
    c = SharedPtr<Tracked>();
    assert(a.use_count() == 1 && "assigning an empty SharedPtr should release ownership");
  }
  assert(Tracked::alive == 0 && "the last copy going away should delete the object");
}
// END TEST 2
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. `b = a` makes `b` stop owning one object and start sharing another. What has to happen to each count?
2. What goes wrong if `b` releases its old object first, and `a` and `b` were the same?
3. Take the parameter by value and swap with it (copy-and-swap): the copy is made before anything is released, and the old object is released when the parameter is destroyed.

**Watch for**
- Self-assignment releasing the object before copying it.
  ```cpp
  SharedPtr& operator=(const SharedPtr& o) {
    release();  // ✗ when &o == this, this can delete the object o points to
    ptr_ = o.ptr_;
  ```
- Assignment that never releases the old object.
  ```cpp
  SharedPtr& operator=(const SharedPtr& o) {
    ptr_ = o.ptr_;  // ✗ the old object's count is never decremented
    cnt_ = o.cnt_;
  ```
- A move that leaves the source still pointing at the object.
  ```cpp
  SharedPtr(SharedPtr&& o) noexcept : ptr_(o.ptr_), cnt_(o.cnt_) {}  // ✗ two owners, count 1
  ```

**Ask**
- **Why does copy-and-swap handle self-assignment?**<br>The parameter is a copy, so it holds its own reference before anything is released; swapping with it and letting it go is safe even when it came from `*this`.

</details>

---

## Step 3 — Many threads (7–10 min)

**Send:**

> Several threads copy and destroy the same `SharedPtr` at once. Does the count stay right?

Tests to add:

```cpp
#include <thread>
#include <vector>

// TEST 3: many threads
{
  {
    SharedPtr<Tracked> a(new Tracked(7));
    std::vector<std::thread> ts;  // copies and destroys from many threads
    for (int i = 0; i < 8; ++i) {
      ts.emplace_back([a] {
        for (int j = 0; j < 10000; ++j) {
          SharedPtr<Tracked> t = a;
          (void)t;
        }
      });
    }
    for (auto& t : ts) {
      t.join();
    }
    assert(a.use_count() == 1 && Tracked::alive == 1 &&
           "copies made and destroyed on other threads should leave the count exact");
  }
  assert(Tracked::alive == 0 && "the last copy going away should delete the object");
}
// END TEST 3
```

Run it under ThreadSanitizer too: `clang++ -std=c++20 -pthread -fsanitize=thread starter.cpp && ./a.out`.

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. Two threads run `++*cnt_` on the same count at once. What can the count end up as?
2. The count has to be a `std::atomic<long>`.
3. Which memory order does the increment need, and which the decrement that may delete the object?

**Watch for**
- A non-atomic count: two threads copying the same pointer corrupt it.
  ```cpp
  ++*cnt_;  // ✗ data race when another thread copies or destroys at once
  ```
- A relaxed decrement: the last owner may delete the object before it sees other owners' writes to it.
  ```cpp
  if (cnt_->fetch_sub(1, std::memory_order_relaxed) == 1) {  // ✗ needs acq_rel
    delete ptr_;
  ```
- Reading the count and decrementing it as two separate steps.
  ```cpp
  cnt_->fetch_sub(1);
  if (cnt_->load() == 0) {  // ✗ two owners can both see 0 and both delete
  ```

**Ask**
- **Which memory order?**<br>Relaxed for the increment; acq_rel for the decrement. The last owner must see every other owner's writes before it deletes the object.

</details>

---

## Extra — `weak_ptr`, `make_shared`, thread safety (discussion only)

**Send:**

> How would you add `weak_ptr`? Why does `make_shared` exist? Is `shared_ptr` itself thread-safe?

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. A `weak_ptr` must be able to ask "is the object still alive?" after the object has been deleted. What has to outlive the object?
2. `make_shared` makes one allocation instead of two. What goes in it?
3. The count is atomic. What about the object, and the `shared_ptr` variable itself?

**Watch for**
- Writing code for these questions: they're discussion only.

**Ask**
- **Add `weak_ptr`.**<br>A second weak count in the control block. The object is deleted when the strong count reaches 0, and the control block when the weak count reaches 0.
- **Why does `make_shared` exist?**<br>One allocation for the object and the control block together, which is better for the cache. The cost: the memory stays allocated until the last `weak_ptr` is gone.
- **Is `shared_ptr` itself thread-safe?**<br>The count is, but the object isn't. Two threads assigning the same `shared_ptr` variable is a race. That's what `std::atomic<std::shared_ptr>` (C++20) is for.

</details>

---

## Solution

[`solution.cpp`](solution.cpp): `step1`, `step2` and `step3` namespaces, one `SharedPtr` each, all tested in its `main()`.

- **Step 1:** a pointer plus a count on the heap; the copy constructor increments, the destructor decrements and deletes both at 0.
- **Step 2:** copy-and-swap assignment (safe for self-assignment) and a move constructor that empties the source.
- **Step 3:** a `std::atomic<long>` count: relaxed increment, acq_rel decrement.
- **Extra:** discussion only (not in `solution.cpp`).

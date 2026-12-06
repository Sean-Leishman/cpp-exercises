# Timer Scheduler

Containers and ownership: a min-heap, cancelling safely, an RAII handle. About 25 minutes.

| Step | Ask for | Minutes |
| --- | --- | --- |
| 1 | `schedule` and `run_due`, earliest first | 0–8 |
| 2 | `cancel(id)`, and callbacks that cancel or schedule while running | 8–15 |
| 3 | An RAII handle that cancels on destruction | 15–25 |
| Extra | A worker thread that sleeps until the next deadline; callbacks that take parameters | spare time |

Build and run: `clang++ -std=c++20 -pthread starter.cpp && ./a.out`. No output means every `assert` passed.

---

## Step 1 — `schedule` and `run_due`, earliest first (0–8 min)

**Send:**

> Write a class that runs callbacks at a given time. `schedule(due, fn)` registers `fn` to run once, at or after time `due`, and returns an id. `run_due(now)` runs everything that's due by now, earliest first. Time is just a number we pass in, so the tests don't need a real clock. Make the test in `main()` pass, and add tests as you go.

**Starter file** (send with the prompt):

```cpp
#include <cassert>
#include <cstdint>
#include <functional>
#include <vector>

// TODO: write a class Scheduler.
// schedule(due, fn) runs fn once, at or after time `due`, and returns an id for the timer.
// run_due(now) runs every timer whose due time is <= now, earliest first.
// Times are milliseconds passed in by the tests; there is no real clock.

int main() {
  // TEST 1: schedule and run_due
  {
    Scheduler s;
    std::vector<int> ran;
    s.schedule(10, [&] { ran.push_back(1); });
    s.schedule(5, [&] { ran.push_back(2); });
    s.schedule(10, [&] { ran.push_back(3); });
    s.run_due(4);
    assert(ran.empty() && "run_due() should not run timers that are not yet due");
    s.run_due(10);
    assert((ran == std::vector<int>{2, 1, 3}) &&
           "run_due() should run earliest first, ties in schedule order");
  }
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. *Which container hands you the earliest timer cheaply, every time?*
2. A min-heap ordered by due time, with something to break ties in schedule order.
3. `std::priority_queue` of `{due, id, fn}` with a comparator on `std::tie(due, id)`, reversed.

**Watch for**
- Comparator the wrong way round: `priority_queue` is a max-heap by default, so it needs `std::greater` or a reversed comparator.
  ```cpp
  return std::tie(a.due, a.id) < std::tie(b.due, b.id);  // ✗ max-heap: latest timer on top
  ```
- No tie-break, so timers with the same due time run in an unspecified order.
  ```cpp
  return a.due > b.due;  // ✗ equal due times pop in any order
  ```
- Copying the `std::function` out of `top()` (it's const) without noticing it may allocate.
  ```cpp
  auto fn = q_.top().fn;  // ✗ const ref: copies, may allocate
  q_.pop();
  ```

**Other solutions that are fine**
- A sorted `std::vector`, inserting at `lower_bound`: O(n) per insert, fine for a few hundred timers.
- `std::multimap<Time, Fn>`: ordered by time with no comparator to write.
- A `std::map` keyed by `(due, id)`: what step 2 needs anyway.

**Ask**
- **Two timers have the same due time. Which runs first?**<br>With a bare heap it's unspecified. Adding a sequence number (the id) to the comparison makes ties run in schedule order, so tests repeat and nothing is starved by later timers with the same time.
- **`top()` returns a const reference. What does that cost?**<br>You can't move the `std::function` out, so it's copied before `pop()`. Fixes: keep the functions in a separate map keyed by id, or use a container you can take elements out of (`std::map::extract`, or a vector with `std::pop_heap` then move from `back()`).
- **Why a heap at all?**<br>O(log n) schedule, O(1) to look at the earliest, O(log n) to remove it, in one contiguous array.

</details>

---

## Step 2 — Cancel, and callbacks that change the scheduler (8–15 min)

**Send:**

> Add `bool cancel(Id)`. Then: a callback, while it runs, cancels another timer and schedules a new one.

Expected shape: `bool cancel(Id)` returns false if the timer already ran or was already cancelled; `size_t size() const` for the test.

Test to add:

```cpp
// TEST 2: cancel, and callbacks that change the scheduler
{
  Scheduler s;
  std::vector<int> ran;
  decltype(s.schedule(0, [] {})) b = 0;
  s.schedule(1, [&] {
    ran.push_back(1);
    s.cancel(b);
    s.schedule(3, [&] { ran.push_back(9); });
  });
  b = s.schedule(2, [&] { ran.push_back(2); });
  auto c = s.schedule(2, [&] { ran.push_back(3); });
  assert(s.cancel(c) && !s.cancel(c) && "cancel() should succeed once and then return false");
  s.run_due(5);
  assert((ran == std::vector<int>{1, 9}) &&
         "run_due() should honour cancels and schedules made by callbacks");
  assert(s.size() == 0 && "size() should be 0 once every timer has run or been cancelled");
}
// END TEST 2
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. *What happens to your loop if the callback it's running erases the next timer?*
2. Cancel needs to find an entry by id; safety needs each entry out of the container before its callback runs.
3. A `std::map` keyed by `(due, id)` plus an id-to-due index; in `run_due`, `extract(begin())` before calling, and look at `begin()` again each time.

**Watch for**
- Iterating the container while calling callbacks: a callback that cancels the next timer invalidates the loop's iterator.
  ```cpp
  auto next = std::next(it);
  it->second();  // ✗ cancel() of next timer leaves `next` dangling
  q_.erase(it);
  it = next;
  ```

**Other solutions that are fine**
- A heap plus a set of cancelled ids ("lazy cancel"): O(1) cancel, but cancelled entries use memory until they reach the top.
- A heap that tracks each entry's position: fastest, but fiddly.
- A timing wheel (a ring of buckets, one per tick): O(1) for everything, with a fixed tick.

**Ask**
- **A callback cancels the next timer while the loop is running. What happens?**<br>Undefined behaviour if the loop holds an iterator to the erased element. Take the earliest entry out before calling it.
- **A callback schedules a new timer due right now. Does it run in the same call?**<br>With this loop, yes, so a callback that keeps rescheduling itself for now never lets `run_due` return. One fix: only run timers whose id is below the next id at the moment `run_due` started.
- **What would you need to know before choosing a cancel design?**<br>How many timers, how often they're cancelled, how precise the timing must be. Rare cancels favour lazy cancel; millions of timers with a coarse tick favour a timing wheel.
- **When does `cancel` return false, and should it?**<br>Already ran, already cancelled, or unknown id. The bool lets callers tell "I stopped it" from "too late".

</details>

---

## Step 3 — An RAII handle (15–25 min)

**Send:**

> Callbacks often capture `this`. If the object is destroyed before its timer fires, the callback uses a dead object. Make that hard to get wrong.

Expected shape: `[[nodiscard]] TimerHandle schedule(Time, std::function<void()>)`. `TimerHandle` is move-only, cancels in its destructor, has `cancel()` and `release()` (let the timer fire anyway), and is safe if the scheduler is destroyed first.

`schedule` now returns a handle instead of an id, so the earlier tests no longer pass against this class: the step 1 test drops its handles, which cancels its timers, and the step 2 test calls `cancel(id)`. Replace the step 1 and step 2 tests with these. The solution keeps the step 2 class as the inner implementation and wraps it; keep a copy of it under its own name if you want all the tests to run.

Tests to add:

```cpp
#include <utility>

// TEST 3: an RAII handle
{
  // handle cancels on destruction; release() keeps the timer
  {
    Scheduler s;
    int fired = 0;
    {
      auto h = s.schedule(1, [&] { ++fired; });
    }  // handle dropped: cancelled
    auto keep = s.schedule(1, [&] { ++fired; });
    auto moved = std::move(keep);  // ownership moves; still one timer
    s.run_due(1);
    assert(fired == 1 && "~TimerHandle() should cancel; a moved handle should keep its timer");
    auto r = s.schedule(2, [&] { ++fired; });
    r.release();
    s.run_due(2);
    assert(fired == 2 && "release() should keep the timer after the handle is gone");
  }
  // the scheduler can die first
  {
    TimerHandle outlives;
    {
      Scheduler s;
      outlives = s.schedule(1, [] {});
    }  // scheduler destroyed first
  }  // handle's destructor is still safe
}
// END TEST 3
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. *What in C++ runs code automatically when an object goes away?*
2. A move-only handle whose destructor cancels the timer, and which notices if the scheduler is already gone.
3. Keep the scheduler's state in a `shared_ptr`; the handle holds a `weak_ptr` plus the id and does nothing when `lock()` returns null.

**Watch for**
- A copyable handle: two copies cancel the same timer twice.
  ```cpp
  ~TimerHandle() {
    cancel();
  }               // copy constructor not deleted
  auto copy = h;  // ✗ compiles: two owners of one timer
  ```
- A move assignment that drops the timer the handle already owned without cancelling it.
  ```cpp
  TimerHandle& operator=(TimerHandle&& o) noexcept {
    s_ = std::move(o.s_);
    id_ = o.id_;  // ✗ old timer never cancelled
    return *this;
  }
  ```

**Other solutions that are fine**
- A comment saying "cancel your timers in your destructor": the weakest; nothing enforces it.
- A handle holding a raw `Scheduler*`: fine only if the scheduler always outlives its handles.
- Callbacks that capture a `weak_ptr` to their owner (via `enable_shared_from_this`): they check it before running.
- No `cancel(id)` at all: `schedule` returns a `shared_ptr` token, the queue keeps a `weak_ptr` to it, and `run_due` skips entries whose token has expired. Works with a plain `std::priority_queue`; cancelled entries stay in the heap until they're due, and a timer can't outlive its handle.

**Ask**
- **Why is the handle's copy constructor deleted?**<br>Ownership of a timer should be unique, so the handle is move-only, like `unique_ptr`.
- **What does `[[nodiscard]]` buy on `schedule()`?**<br>A warning if the caller drops the handle, which would cancel the timer immediately.
- **A class stores its `TimerHandle` as a member and captures `this` in the callback. Where should the member go?**<br>Last. Members are destroyed in reverse order, so the handle goes first and the timer is cancelled before the members the callback uses.
- **What if the scheduler dies before the handle?**<br>With a raw pointer the handle's destructor calls into a dead object; with a `weak_ptr`, `lock()` returns null and it does nothing.

</details>

---

## Extra — A worker thread on a real clock

**Send:**

> Run the timers on a real clock, on a background thread.

In the solution.

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. *What should the worker do between timers, and what if a sooner one arrives?*
2. Sleep on a condition variable until the next deadline; `schedule()` notifies so the worker recomputes.
3. Loop: `wait_until` the earliest due time, take due callbacks out under the lock, release it, run them, re-lock.

**Watch for**
- Holding the lock while running callbacks: a callback that calls `schedule()` deadlocks.
  ```cpp
  std::unique_lock lk(m_);
  for (auto& fn : s_.take_due(Now())) {
    fn();  // ✗ fn calling schedule_in() deadlocks
  }
  ```
- A `std::thread` member declared before what it uses: make it the last member so it starts after them.
  ```cpp
  std::thread worker_;  // ✗ runs before m_ and cv_ exist
  std::mutex m_;
  std::condition_variable cv_;
  ```

**Ask**
- **The worker sleeps until 10:00 and someone schedules a timer for 09:59?**<br>Nothing happens unless `schedule()` notifies the condition variable so the worker recomputes its deadline.
- **Why loop instead of trusting the wake-up?**<br>Spurious wake-ups, and the earliest timer may have been cancelled meanwhile.
- **A callback throws?**<br>It leaves the thread function and `std::terminate` kills the program: catch around each callback.
- **Clean shutdown?**<br>Set a stop flag under the lock, notify, join; decide whether pending timers run or are dropped.

</details>

---

## Extra — Callbacks that take parameters

**Send:**

> Let `schedule` take any callable and its arguments: `schedule(t, f, a, b)` later calls `f(a, b)`.

Tested in [`extra_args.cpp`](extra_args.cpp).

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. *Where do `a` and `b` live between `schedule` and the call?*
2. Capture the callable and its arguments in a lambda, and store that lambda as the task.
3. A variadic template that captures with `std::forward` and calls `std::invoke(std::move(f), std::move(args)...)`.

**Watch for**
- Storing tasks as `std::function`: move-only arguments like `std::unique_ptr` won't compile; use `std::move_only_function<void()>` (C++23).
  ```cpp
  std::map<std::pair<Time, Id>, std::function<void()>> q_;  // ✗ rejects move-only captures
  ```
- `std::move` instead of `std::forward`, which steals from the caller's named variables.
  ```cpp
  // ✗ empties caller's lvalues
  return add(due, [f = std::move(f), ... args = std::move(args)](Time) mutable {
    std::invoke(std::move(f), std::move(args)...);
  });
  ```

**Other solutions that are fine**
- `std::bind_front` (or `std::bind`): no template of your own to write.
- A `std::tuple` plus `std::apply`: the usual way before C++20's pack capture.
- Arguing that callers can already do this with a lambda: keeps the API small.

**Ask**
- **Why `std::forward` and not `std::move`?**<br>`Args&&` is a forwarding reference: `std::forward` moves only what the caller passed as a temporary; `std::move` would steal the caller's variables.
- **I pass `std::ref(x)` where `x` is a local. Is that safe?**<br>Only if `x` outlives the timer: the task stores a reference.
- **Can I schedule a member function?**<br>Yes, via `std::invoke` with an object pointer; same lifetime question for that object.

</details>

---

## Solution

[`solution.cpp`](solution.cpp): one class per step (`SchedulerA`, `SchedulerB`, `SchedulerC` with `TimerHandle`) plus the worker-thread extra (`ThreadedScheduler`), all tested in its `main()`.

- **Step 1:** a `std::priority_queue` reversed into a min-heap on `(due, id)`, so ties run in schedule order.
- **Step 2:** a `std::map` keyed by `(due, id)` plus an id-to-due index; each entry is extracted before its callback runs.
- **Step 3:** state in a `shared_ptr`; a move-only `TimerHandle` holding a `weak_ptr` cancels in its destructor.
- **Extra (worker):** `wait_until` the next deadline, `schedule` notifies, callbacks run with the lock released.
- **Extra (parameters):** capture `f` and `args...` in the task and store it as `std::move_only_function<void()>`.

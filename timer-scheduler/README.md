# Timer Scheduler

Containers and ownership: a min-heap, cancelling safely, an RAII handle. About 25 minutes.

| Step | Ask for | Minutes |
| --- | --- | --- |
| 1 | `schedule` and `run_due`, earliest first | 0–8 |
| 2 | `cancel(id)`, and callbacks that cancel or schedule while running | 8–15 |
| 3 | An RAII handle that cancels on destruction | 15–25 |
| Extra | A worker thread that sleeps until the next deadline; callbacks that take parameters | spare time |

---

## 1. Send this

> Write a class that runs callbacks at a given time. `schedule(due, fn)` registers `fn` to run once, at or after time `due`, and returns an id. `run_due(now)` runs everything that's due by now, earliest first. Time is just a number we pass in, so the tests don't need a real clock. Make the test in `main()` pass, and add tests as you go.

Build and run: `clang++ -std=c++20 -pthread starter.cpp && ./a.out`. No output means every `assert` passed.

```cpp
#include <cassert>
#include <cstdint>
#include <functional>
#include <vector>

using Time = int64_t;  // milliseconds; tests pass "now" explicitly, no real clock
using Id = uint64_t;

class Scheduler {
 public:
  // Run fn once, at or after time `due`. Returns an id for the timer.
  Id schedule(Time due, std::function<void()> fn) {
    (void)due; (void)fn;
    return 0;  // TODO
  }
  // Run every timer whose due time is <= now, earliest first.
  void run_due(Time now) {
    (void)now;  // TODO
  }
};

// ---- Tests ----
int main() {
  Scheduler s;
  std::vector<int> ran;
  s.schedule(10, [&] { ran.push_back(1); });
  s.schedule(5, [&] { ran.push_back(2); });
  s.schedule(10, [&] { ran.push_back(3); });
  s.run_due(4);
  assert(ran.empty());
  s.run_due(10);
  assert((ran == std::vector<int>{2, 1, 3}));  // earliest first; ties in schedule order
}
```

---

## 2. Then send these, one at a time

### Step 2: cancel, and callbacks that change the scheduler

> Add `bool cancel(Id)`. Then: a callback, while it runs, cancels another timer and schedules a new one.

Expected shape: `bool cancel(Id)` returns false if the timer already ran or was already cancelled; `size_t size() const` for the test.

Test to add:

```cpp
{
  Scheduler s;
  std::vector<int> ran;
  Id b = 0;
  s.schedule(1, [&] { ran.push_back(1); s.cancel(b); s.schedule(3, [&] { ran.push_back(9); }); });
  b = s.schedule(2, [&] { ran.push_back(2); });
  Id c = s.schedule(2, [&] { ran.push_back(3); });
  assert(s.cancel(c) && !s.cancel(c));
  s.run_due(5);
  assert((ran == std::vector<int>{1, 9}));
  assert(s.size() == 0);
}
```

### Step 3: an RAII handle

> Callbacks often capture `this`. If the object is destroyed before its timer fires, the callback uses a dead object. Make that hard to get wrong.

Expected shape: `[[nodiscard]] TimerHandle schedule(Time, std::function<void()>)`. `TimerHandle` is move-only, cancels in its destructor, has `cancel()` and `release()` (let the timer fire anyway), and is safe if the scheduler is destroyed first.

`schedule` now returns a handle instead of an `Id`, so the step 2 test no longer compiles against this class. The solution keeps the step 2 class as the inner implementation and wraps it; keep a copy of it under its own name if you want both tests to run.

Tests to add:

```cpp
{  // handle cancels on destruction; release() keeps the timer
  Scheduler s;
  int fired = 0;
  { auto h = s.schedule(1, [&] { ++fired; }); }  // handle dropped: cancelled
  auto keep = s.schedule(1, [&] { ++fired; });
  auto moved = std::move(keep);                   // ownership moves; still one timer
  s.run_due(1);
  assert(fired == 1);
  auto r = s.schedule(2, [&] { ++fired; });
  r.release();
  s.run_due(2);
  assert(fired == 2);
}
{  // the scheduler can die first
  TimerHandle outlives;
  { Scheduler s; outlives = s.schedule(1, [] {}); }  // scheduler destroyed first
}                                                     // handle's destructor is still safe
```

---

## 3. Solution

[`solution.cpp`](solution.cpp): one class per step (`SchedulerA`, `SchedulerB`, `SchedulerC` with `TimerHandle`) plus the worker-thread extra (`ThreadedScheduler`), all tested in its `main()`.

- **Step 1:** `std::priority_queue` of `{due, id, fn}` with a reversed comparator on `std::tie(due, id)`: a min-heap, and the id breaks ties in schedule order.
- **Step 2:** a `std::map` keyed by `(due, id)` plus an `unordered_map` from id to due, so `cancel` can find and really remove the entry. In `run_due`, take the earliest entry out (`extract`) **before** calling it, and look at `begin()` again each time round the loop.
- **Step 3:** the scheduler keeps its state in a `shared_ptr`; `TimerHandle` holds a `weak_ptr` and the id. Copy is deleted, move transfers ownership, the destructor calls `cancel()`, and `lock()` returning null means the scheduler is gone, so do nothing.
- **Extra:** a worker thread `wait_until`s the next deadline; `schedule_in` notifies so it recomputes; due callbacks are taken out under the lock and run with it released.

Other designs that are fine: for step 1, a sorted `std::vector` with insertion at `lower_bound` (O(n) per insert, fine for a few hundred timers), `std::multimap<Time, Fn>`, or the step 2 map straight away. For step 2, a heap plus a set of cancelled ids ("lazy cancel": O(1) cancel, but cancelled entries use memory until they reach the top), a heap that tracks each entry's position (fastest, fiddly), or a timing wheel (a ring of buckets, one per tick: O(1) for everything with a fixed tick). For step 3, from weakest: a comment saying "cancel your timers in your destructor"; a handle holding a raw `Scheduler*` (fine only if the scheduler always outlives its handles); callbacks that capture a `weak_ptr` to their owner (via `enable_shared_from_this`) and check it before running.

---

## 4. What you may run into

**Common mistakes**
- Comparator the wrong way round: `priority_queue` is a max-heap by default, so it needs `std::greater` or a reversed comparator.
- No tie-break, so timers with the same due time run in an unspecified order.
- Iterating the container while calling callbacks: a callback that cancels the next timer invalidates the loop's iterator.
- Copying the `std::function` out of `top()` (it's const) without noticing it may allocate.
- A copyable handle: two copies cancel the same timer twice.
- In the extra, holding the lock while running callbacks: a callback that calls `schedule()` deadlocks.

**Questions and answers**
- *Two timers have the same due time. Which runs first?* With a bare heap it's unspecified. Adding a sequence number (the id) to the comparison makes ties run in schedule order, so tests repeat and nothing is starved by later timers with the same time.
- *`top()` returns a const reference. What does that cost?* You can't move the `std::function` out, so it's copied before `pop()`. Fixes: keep the functions in a separate map keyed by id, or use a container you can take elements out of (`std::map::extract`, or a vector with `std::pop_heap` then move from `back()`).
- *Why a heap at all?* O(log n) schedule, O(1) to look at the earliest, O(log n) to remove it, in one contiguous array.
- *A callback cancels the next timer while the loop is running. What happens?* Undefined behaviour if the loop holds an iterator to the erased element. Take the earliest entry out before calling it.
- *A callback schedules a new timer due right now. Does it run in the same call?* With this loop, yes, so a callback that keeps rescheduling itself for now never lets `run_due` return. One fix: only run timers whose id is below the next id at the moment `run_due` started.
- *What would you need to know before choosing a cancel design?* How many timers, how often they're cancelled, how precise the timing must be. Rare cancels favour lazy cancel; millions of timers with a coarse tick favour a timing wheel.
- *When does `cancel` return false, and should it?* Already ran, already cancelled, or unknown id. The bool lets callers tell "I stopped it" from "too late".
- *Why is the handle's copy constructor deleted?* Ownership of a timer should be unique, so the handle is move-only, like `unique_ptr`.
- *What does `[[nodiscard]]` buy on `schedule()`?* A warning if the caller drops the handle, which would cancel the timer immediately.
- *A class stores its `TimerHandle` as a member and captures `this` in the callback. Where should the member go?* Last. Members are destroyed in reverse order, so the handle goes first and the timer is cancelled before the members the callback uses.
- *What if the scheduler dies before the handle?* With a raw pointer the handle's destructor calls into a dead object; with a `weak_ptr`, `lock()` returns null and it does nothing.

**Extras, if there's time**
- A worker thread on a real clock (in the solution). *The worker sleeps until 10:00 and someone schedules a timer for 09:59?* Nothing happens unless `schedule()` notifies the condition variable so the worker recomputes its deadline. *Why loop instead of trusting the wake-up?* Spurious wake-ups, and the earliest timer may have been cancelled meanwhile. *A callback throws?* It leaves the thread function and `std::terminate` kills the program: catch around each callback. *Clean shutdown?* Set a stop flag under the lock, notify, join; decide whether pending timers run or are dropped. `std::thread` is the last member so it starts after what it uses.
- Callbacks that take parameters (tested in [`extra_args.cpp`](extra_args.cpp)): `schedule(t, f, a, b)` later calls `f(a, b)`. A template that captures `f` and `args...` with `std::forward` and calls `std::invoke(std::move(f), std::move(args)...)`. Store tasks as `std::move_only_function<void()>` (C++23) so move-only arguments like `std::unique_ptr` work; `std::function` needs a copyable callable. `std::bind_front`, or a `std::tuple` plus `std::apply`, are fine too, as is arguing that callers can already do this with a lambda. `std::ref(x)` to a local is safe only if `x` outlives the timer; member functions work via `std::invoke` with the same lifetime question.

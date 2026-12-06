# Bounded Queue

Concurrency: condition variables, a full queue, clean shutdown. About 25 minutes.

| Step | Ask for | Minutes |
| --- | --- | --- |
| 1 | Thread-safe `push`; `pop` waits for an item | 0–8 |
| 2 | A capacity: `push` waits while full | 8–14 |
| 3 | `close()`: wake everyone, drain what's left, then report "closed" | 14–22 |
| Extra | `pop` with a timeout; many consumers | spare time |

---

## 1. Send this

> Write a queue that producer threads push into and consumer threads pop from. `pop()` waits until there's an item. Make the test in `main()` pass, and add tests as you go.

Build and run: `clang++ -std=c++20 -pthread starter.cpp && ./a.out`. No output means every `assert` passed.

```cpp
#include <cassert>
#include <deque>
#include <thread>

// A queue shared by producer and consumer threads. pop() waits until there's an item.
class Queue {
 public:
  void push(int v) { q_.push_back(v); }  // TODO: make it safe from many threads
  int pop() {                            // TODO: wait until there's an item
    int v = q_.front();
    q_.pop_front();
    return v;
  }
 private:
  std::deque<int> q_;
};

// ---- Tests ----
int main() {
  Queue q;
  std::thread consumer([&] { assert(q.pop() == 1 && q.pop() == 2); });
  q.push(1);
  q.push(2);
  consumer.join();
}
```

---

## 2. Then send these, one at a time

### Step 2: a capacity

> Producers are faster than consumers and memory is growing. Give the queue a capacity: `push` waits while it's full.

Test to add:

```cpp
#include <atomic>
#include <chrono>

{
  Queue q(2);
  std::atomic<int> pushed{0};
  std::thread p([&] { for (int i = 0; i < 5; ++i) { q.push(i); ++pushed; } });
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  assert(pushed == 2);                               // producer blocked: full at capacity 2
  for (int i = 0; i < 5; ++i) assert(q.pop() == i);  // FIFO
  p.join();
}
```

### Step 3: `close()`

> The program is shutting down. Add `close()`. After it, `push` fails, consumers get everything still queued, then learn the queue is finished. No thread may stay blocked.

Expected shape: `bool push(T)`, `std::optional<T> pop()`, `void close()`. Consumer loop: `while (auto v = q.pop()) handle(*v);`

Tests to add:

```cpp
#include <vector>

{  // 4 producers x 1000 items, 3 consumers; close after producers finish
  Queue q(8);
  std::atomic<long> sum{0}, count{0};
  std::vector<std::thread> prod, cons;
  for (int c = 0; c < 3; ++c)
    cons.emplace_back([&] { while (auto v = q.pop()) { sum += *v; ++count; } });
  for (int p = 0; p < 4; ++p)
    prod.emplace_back([&] { for (int i = 1; i <= 1000; ++i) assert(q.push(i)); });
  for (auto& t : prod) t.join();
  q.close();
  for (auto& t : cons) t.join();
  assert(count == 4000 && sum == 4L * 500500);
  assert(!q.push(1));  // closed
}
{  // close() wakes a producer blocked on full and a consumer blocked on empty
  Queue full(1);
  assert(full.push(1));
  std::thread blocked([&] { assert(!full.push(2)); });
  Queue empty(1);
  std::thread waiting([&] { assert(!empty.pop()); });
  std::this_thread::sleep_for(std::chrono::milliseconds(30));
  full.close();
  empty.close();
  blocked.join();
  waiting.join();
  assert(full.pop() == 1 && !full.pop());  // item queued before close is still delivered
}
```

---

## 3. Solution

[`solution.cpp`](solution.cpp): one class per step (`QueueA`, `QueueB`, `BoundedQueue`) plus the extra, all tested in its `main()`.

- **Step 1:** mutex + one condition variable; `wait(lk, [&]{ return !q_.empty(); })`. Notify after unlocking.
- **Step 2:** a second condition variable, `not_full_`. `pop` notifies `not_full_`, `push` notifies `not_empty_`.
- **Step 3:** a `closed_` flag set **under the mutex**; both predicates also check `closed_`; `close()` calls `notify_all` on both. `pop` returns `nullopt` only when closed *and* empty.
- **Extra:** `pop_for(timeout, bool* closed)` using `wait_for`, telling timeout apart from closed.

Other designs that are fine: `while (q_.empty()) cv.wait(lk);` instead of the predicate; one condition variable with `notify_all` (correct, more wake-ups); a ring buffer instead of a deque; for step 3, throwing on closed or a per-consumer "poison pill" (each has a cost worth naming).

---

## 4. What you may run into

**Common mistakes**
- `wait()` with no predicate or loop: a spurious wake-up pops from an empty deque.
- Sleeping or spinning instead of a condition variable.
- Checking `empty()` and popping under two separate lock acquisitions.
- `notify_one` in `close()`: all but one waiter sleep forever and `join()` hangs.
- Setting `closed_` outside the mutex (even as an atomic): a waiter can check the predicate, miss the notify, then sleep forever.
- `close()` silently dropping queued items.

**Questions and answers**
- *Why does `wait()` take a predicate?* Spurious wake-ups, another consumer taking the item first, and a notify sent before this thread started waiting. The predicate is re-checked under the lock.
- *Why does `wait()` need the lock?* It releases the mutex and sleeps atomically, so a push can't slip in between the check and the sleep and lose its notify.
- *Why two condition variables?* Producers wait for "not full", consumers for "not empty". With one, `notify_one` can wake the wrong kind of thread.
- *Alternatives to blocking a full producer?* `try_push` that drops and counts, drop the oldest, or push back to the source. Depends on whether losing data is acceptable.
- *What does `pop()` return on a closed queue that still has items?* The items, until empty, then "closed".
- *Who calls `close()`?* The owner, after joining all producers.

**Extras, if there's time**
- `pop_for` with a timeout (in the solution).
- "16 consumers fight over one lock": pop many per lock (swap the whole deque out), one queue per consumer, or lock-free. For a single-producer/single-consumer ring buffer: producer writes the item then stores tail with `release`; consumer loads tail with `acquire`; head and tail on separate cache lines.

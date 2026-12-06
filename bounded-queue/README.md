# Bounded Queue

Concurrency: condition variables, a full queue, clean shutdown. About 25 minutes.

| Step | Ask for | Minutes |
| --- | --- | --- |
| 1 | Thread-safe `push`; `pop` waits for an item | 0–8 |
| 2 | A capacity: `push` waits while full | 8–14 |
| 3 | `close()`: wake everyone, drain what's left, then report "closed" | 14–22 |
| 4 | Close automatically when the last producer is gone (RAII) | 22–28 |
| Extra | `pop` with a timeout; many consumers | spare time |

Build and run: `clang++ -std=c++20 -pthread starter.cpp && ./a.out`. No output means every `assert` passed.

---

## Step 1 — Thread-safe `push`; `pop` waits for an item (0–8 min)

**Send:**

> Write a queue that producer threads push into and consumer threads pop from. `pop()` waits until there's an item. Make the test in `main()` pass, and add tests as you go.

**Starter file** (send with the prompt):

```cpp
#include <atomic>
#include <cassert>
#include <chrono>
#include <deque>
#include <thread>
#include <vector>

// TODO: write a class Queue that producer and consumer threads share.
// push(int) adds an item; pop() waits until there's an item, then returns it.

int main() {
  // TEST 1: push, and pop waits
  {
    {
      Queue q;
      std::thread consumer([&] {
        assert(q.pop() == 1 && q.pop() == 2 &&
               "pop() should wait for and return items in push order");
      });
      // consumer is now waiting on an empty queue
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      q.push(1);
      q.push(2);
      consumer.join();
    }
    {
      // 4 producers and 4 consumers, 1000 items each way
      Queue q;
      std::atomic<long> sum{0};
      std::vector<std::thread> ts;
      for (int p = 0; p < 4; ++p) {
        ts.emplace_back([&] {
          for (int i = 1; i <= 1000; ++i) {
            q.push(i);
          }
        });
      }
      for (int c = 0; c < 4; ++c) {
        ts.emplace_back([&] {
          for (int i = 0; i < 1000; ++i) {
            sum += q.pop();
          }
        });
      }
      for (auto& t : ts) {
        t.join();
      }
      assert(sum == 4L * 500500 && "pop() should deliver every pushed item exactly once");
    }
  }
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. What should `pop()` do when the deque is empty, and what tells it an item has arrived?
2. A mutex guards the deque; a condition variable lets `pop` sleep until `push` signals.
3. Lock in `pop`, `wait` with "not empty" as the predicate, take the front; `push` notifies after unlocking.

**Watch for**
- `wait()` with no predicate or loop: a spurious wake-up pops from an empty deque.
  ```cpp
  std::unique_lock lk(m_);
  not_empty_.wait(lk);  // ✗ nothing re-checks q_.empty() after waking
  int v = q_.front();
  ```
- Sleeping or spinning instead of a condition variable.
  ```cpp
  while (q_.empty()) {  // ✗ polls instead of sleeping on a condition variable
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  ```
- Checking `empty()` and popping under two separate lock acquisitions.
  ```cpp
  {
    std::unique_lock lk(m_);
    not_empty_.wait(lk, [this] { return !q_.empty(); });
  }
  std::lock_guard lk(m_);  // ✗ another consumer may pop in between
  int v = q_.front();
  ```

- Popping from the front of a `std::vector`: correct, but every pop shifts all the remaining items.
  ```cpp
  int v = q_.front();
  q_.erase(q_.begin());  // ✗ O(n) per pop: use a deque or a ring buffer
  ```

**Other solutions that are fine**
- `while (q_.empty()) cv.wait(lk);`: the predicate overload written out; same behaviour.
- Notifying while still holding the lock: correct, slightly slower.

**Ask**
- **Why does `wait()` take a predicate?**<br>Spurious wake-ups, another consumer taking the item first, and a notify sent before this thread started waiting. The predicate is re-checked under the lock.
- **Why does `wait()` need the lock?**<br>It releases the mutex and sleeps atomically, so a push can't slip in between the check and the sleep and lose its notify.
- **Why a `std::deque` and not a `std::vector`?**<br>A queue pops from the front: `vector::erase(begin())` shifts every element, O(n) per pop, while `deque::pop_front()` is O(1). A ring buffer over a fixed-size vector (head and tail indices) is also fine, and suits the bounded version in step 2.

</details>

---

## Step 2 — A capacity (8–14 min)

**Send:**

> Producers are faster than consumers and memory is growing. Give the queue a capacity: `push` waits while it's full.

Replace the step 1 tests with these: a `Queue` now needs a capacity, so `Queue q;` no longer compiles. They also add the capacity test.

```cpp
#include <atomic>
#include <chrono>

// TEST 2: a capacity
{
  {
    // the step 1 test, with a capacity
    Queue q(2);
    std::thread consumer([&] {
      assert(q.pop() == 1 && q.pop() == 2 &&
             "pop() should wait for and return items in push order");
    });
    // consumer is now waiting on an empty queue
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    q.push(1);
    q.push(2);
    consumer.join();
  }
  {
    // the step 1 many-threads test, with a capacity: producers block too
    Queue q(2);
    std::atomic<long> sum{0};
    std::vector<std::thread> ts;
    for (int p = 0; p < 4; ++p) {
      ts.emplace_back([&] {
        for (int i = 1; i <= 1000; ++i) {
          q.push(i);
        }
      });
    }
    for (int c = 0; c < 4; ++c) {
      ts.emplace_back([&] {
        for (int i = 0; i < 1000; ++i) {
          sum += q.pop();
        }
      });
    }
    for (auto& t : ts) {
      t.join();
    }
    assert(sum == 4L * 500500 && "pop() should deliver every pushed item exactly once");
  }
  {
    Queue q(2);
    std::atomic<int> pushed{0};
    std::thread p([&] {
      for (int i = 0; i < 5; ++i) {
        q.push(i);
        ++pushed;
      }
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    assert(pushed == 2 && "push() should block once the queue holds 2 items");
    for (int i = 0; i < 5; ++i) {
      assert(q.pop() == i && "pop() should return items in FIFO order");
    }
    p.join();
  }
}
// END TEST 2
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. What is a producer on a full queue waiting for, and who knows when it changes?
2. Producers wait for "not full", consumers for "not empty": two different conditions.
3. Add a second condition variable; `push` waits for `size() < cap`, `pop` notifies it after removing.

**Watch for**
- One condition variable with `notify_one`: it can wake a thread of the wrong kind while the right one keeps waiting.
  ```cpp
  cv_.wait(lk, [this] { return q_.size() < cap_; });  // producers and consumers share cv_
  q_.push_back(v);
  cv_.notify_one();  // ✗ may wake another producer, not a consumer
  ```

**Other solutions that are fine**
- One condition variable with `notify_all`: correct, but wakes producers and consumers that can't proceed.
- A fixed-size ring buffer instead of a deque: no allocation per item.

**Ask**
- **Why two condition variables?**<br>Producers wait for "not full", consumers for "not empty". With one, `notify_one` can wake the wrong kind of thread.
- **Alternatives to blocking a full producer?**<br>`try_push` that drops and counts, drop the oldest, or push back to the source. Depends on whether losing data is acceptable.

</details>

---

## Step 3 — `close()` (14–22 min)

**Send:**

> The program is shutting down. Add `close()`. After it, `push` fails, consumers get everything still queued, then learn the queue is finished. No thread may stay blocked.

Expected shape: `bool push(T)`, `std::optional<T> pop()`, `void close()`. Consumer loop: `while (auto v = q.pop()) handle(*v);`

Tests to add:

```cpp
#include <vector>

// TEST 3: close()
{
  {
    // 4 producers x 1000 items, 3 consumers; close after producers finish
    Queue q(8);
    std::atomic<long> sum{0}, count{0};
    std::vector<std::thread> prod, cons;
    for (int c = 0; c < 3; ++c) {
      cons.emplace_back([&] {
        while (auto v = q.pop()) {
          sum += *v;
          ++count;
        }
      });
    }
    for (int p = 0; p < 4; ++p) {
      prod.emplace_back([&] {
        for (int i = 1; i <= 1000; ++i) {
          assert(q.push(i) && "push() should succeed while the queue is open");
        }
      });
    }
    for (auto& t : prod) {
      t.join();
    }
    q.close();
    for (auto& t : cons) {
      t.join();  // consumers drained everything, then got nullopt
    }
    assert(count == 4000 && sum == 4L * 500500 &&
           "pop() should deliver every pushed item exactly once");
    assert(!q.push(1) && "push() should fail after close()");
  }
  {
    // close() wakes a producer blocked on full and a consumer blocked on empty
    Queue full(1);
    assert(full.push(1) && "push() should succeed on an open queue with room");
    std::thread blocked([&] {
      assert(!full.push(2) && "close() should wake a producer blocked on a full queue");
    });
    Queue empty(1);
    std::thread waiting([&] {
      assert(!empty.pop() && "close() should wake a consumer blocked on an empty queue");
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    full.close();
    empty.close();
    blocked.join();
    waiting.join();
    assert(full.pop() == 1 && !full.pop() &&
           "pop() should deliver items queued before close(), then nullopt");
  }
}
// END TEST 3
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. A thread is asleep inside `wait()`: what has to change, and who has to be told, for it to wake and return?
2. A closed flag that both wait predicates also check, and a `close()` that wakes every waiter.
3. Set `closed_` under the mutex, `notify_all` both condition variables; `pop` returns `nullopt` only when closed *and* empty.

**Watch for**
- `notify_one` in `close()`: all but one waiter sleep forever and `join()` hangs.
  ```cpp
  void close() {
    {
      std::lock_guard lk(m_);
      closed_ = true;
    }
    not_empty_.notify_one();  // ✗ wakes one waiter; the rest hang
  }
  ```
- Setting `closed_` outside the mutex (even as an atomic): a waiter can check the predicate, miss the notify, then sleep forever.
  ```cpp
  void close() {
    closed_ = true;  // ✗ no lock: a waiter can miss this
    not_empty_.notify_all();
  ```
- `close()` silently dropping queued items.
  ```cpp
  {
    std::lock_guard lk(m_);
    closed_ = true;
    q_.clear();
  }  // ✗ queued items never reach consumers
  ```

**Other solutions that are fine**
- `pop` throws a `QueueClosed` exception: can't be ignored, but heavy-handed for normal shutdown.
- A "poison pill" item pushed once per consumer: no interface change, but needs a special value and the consumer count.
- `close()` discards queued items: faster shutdown, but loses data; fine only if stated.

**Ask**
- **What does `pop()` return on a closed queue that still has items?**<br>The items, until empty, then "closed".
- **Who calls `close()`?**<br>The owner, after joining all producers.

</details>

---

## Step 4 — Close the queue automatically (RAII) (22–28 min)

**Send:**

> Every producer has to remember to call `close()`, and if a producer thread throws, nobody does and the consumers wait forever. Add a `Producer` handle that threads push through, so the queue closes itself when the last `Producer` is gone.

Expected shape: `Producer(Queue&)`, copyable, with `bool push(int) const`.

Tests to add:

```cpp
#include <memory>
#include <stdexcept>

// TEST 4: RAII producers close the queue
{
  {
    Queue q(4);
    std::atomic<long> sum{0};
    std::vector<std::thread> cons;
    for (int c = 0; c < 2; ++c) {
      cons.emplace_back([&] {
        while (auto v = q.pop()) {
          sum += *v;
        }
      });
    }
    {
      Producer p(q);
      std::vector<std::thread> prod;
      for (int i = 0; i < 3; ++i) {
        // each thread owns a copy of the producer
        prod.emplace_back([p] {
          for (int k = 1; k <= 100; ++k) {
            p.push(k);
          }
        });
      }
      for (auto& t : prod) {
        t.join();
      }
    }
    // the last Producer is gone, so the queue has closed itself and consumers finish
    for (auto& t : cons) {
      t.join();
    }
    assert(sum == 3 * 5050 && "the queue should close once every Producer is destroyed");
  }
  {
    Queue q(4);
    std::thread consumer([&] {
      while (q.pop()) {
      }
    });
    try {
      Producer p(q);
      p.push(1);
      throw std::runtime_error("producer failed");
    } catch (const std::runtime_error&) {
    }
    // would hang here if the throw had left the queue open
    consumer.join();
    assert(!q.push(2) && "a Producer destroyed by an exception should still close the queue");
  }
}
// END TEST 4
```

If a test hangs on `join()`, the queue never closed.

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. What runs automatically when the last copy of something goes away?
2. The destructor of the last copy: so the copies need a shared count.
3. A `std::shared_ptr` already counts copies; give it a deleter that calls `close()` instead of `delete`.

**Watch for**
- A `shared_ptr` to the queue with the default deleter: the last copy deletes a queue it doesn't own.
  ```cpp
  closer_(&q)  // ✗ default deleter: deletes the caller's queue
  ```
- Closing in every `Producer`'s destructor, not just the last one: the first copy to go closes the queue for everyone.
  ```cpp
  ~Producer() {
    q_->close();  // ✗ the other producers can no longer push
  }
  ```
- A hand-written count that isn't thread-safe: copies are made and destroyed on different threads.
  ```cpp
  ~Producer() {
    if (--*count_ == 0) {  // ✗ plain int: two threads can both see 1
  ```

**Other solutions that are fine**
- A producer count inside the queue (`add_producer()` / `remove_producer()` under the mutex), closing when it hits zero: more code, but no `shared_ptr` trick.
- `std::atomic<int>` shared by the copies, with the copy constructor and destructor written by hand: the rule of five in miniature.
- A scope guard that calls `close()` at the end of each producer thread: simpler, but every thread must remember to create it.

**Ask**
- **What must outlive every `Producer`?**<br>The queue: the handles hold a plain pointer to it. Who owns the queue, and how do you make sure it lives long enough?
- **Why does the exception test pass?**<br>Unwinding runs the `Producer`'s destructor like any other scope exit, and that's the last copy, so the queue closes.
- **Where else is this pattern used?**<br>Go channels close when the sender closes them; Rust's `mpsc` channel ends when every `Sender` is dropped.

</details>

---

## Extra — `pop` with a timeout; many consumers

Test to add:

```cpp
// TEST EXTRA: pop with a timeout
{
  Queue q(1);
  bool closed = true;
  assert(!q.pop_for(std::chrono::milliseconds(20), &closed) && !closed &&
         "pop_for() should time out and report the queue still open");
  q.close();
  assert(!q.pop_for(std::chrono::milliseconds(20), &closed) && closed &&
         "pop_for() should return empty and report closed after close()");
}
// END TEST EXTRA
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. When `pop` gives up after a timeout, how does the caller tell "nothing arrived" from "closed"?
2. `wait_for` takes a duration and the same predicate, and returns whether the predicate became true.
3. `pop_for(timeout, bool* closed)`: `wait_for` with the step 3 predicate, and report closed separately.

**Watch for**
- Returning `nullopt` for both timeout and closed with no way to tell them apart.
  ```cpp
  if (!not_empty_.wait_for(lk, d, pred)) {
    return std::nullopt;  // timed out
  }
  if (q_.empty()) {
    return std::nullopt;  // ✗ closed looks exactly like a timeout
  }
  ```

**Other solutions that are fine** (many consumers fighting over one lock)
- Pop many per lock (swap the whole deque out): far fewer lock acquisitions.
- One queue per consumer, producers spreading work: consumers stop sharing a lock.
- Lock-free queue: manageable for one producer and one consumer; many of each is much harder, use a proven library.

**Ask**
- **16 consumers are slow because they fight over one lock. What would you do?**<br>Pop many per lock, one queue per consumer, or lock-free.
- **Where do acquire and release go in a single-producer/single-consumer ring buffer?**<br>Producer writes the item then stores tail with `release`; consumer loads tail with `acquire`; head and tail on separate cache lines.

</details>

---

## Solution

[`solution.cpp`](solution.cpp): one class per step (`QueueA`, `QueueB`, `BoundedQueue`) plus the extra, all tested in its `main()`.

- **Step 1:** mutex + one condition variable; `wait` with a "not empty" predicate.
- **Step 2:** a second condition variable, `not_full_`; each side notifies the other.
- **Step 3:** `closed_` set under the mutex, checked by both predicates, `notify_all` on both in `close()`.
- **Step 4:** a `Producer` holding a `shared_ptr` whose deleter calls `close()`; copies share the count, the last one closes the queue.
- **Extra:** `pop_for` using `wait_for`, telling timeout apart from closed.

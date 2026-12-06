# Event Bus

Changing a container while you loop over it, and RAII subscriptions. About 25 minutes.

| Step | Ask for | Minutes |
| --- | --- | --- |
| 1 | `subscribe` and `publish` | 0–5 |
| 2 | `unsubscribe(id)`, including from inside a handler during `publish` | 5–15 |
| 3 | An RAII `Subscription` that unsubscribes on destruction | 15–22 |
| Extra | `publish` and `subscribe` from many threads | spare time |

Build and run: `clang++ -std=c++20 -pthread starter.cpp && ./a.out`. No output means every `assert` passed.

---

## Step 1 — `subscribe` and `publish` (0–5 min)

**Send:**

> Write an event bus. Code subscribes a handler; `publish(event)` calls every handler that's subscribed. Make the test in `main()` pass, and add tests as you go.

**Starter file** (send with the prompt):

```cpp
#include <cassert>
#include <functional>
#include <string>
#include <vector>

// TODO: write a class EventBus.
// subscribe(handler) registers a handler; publish(event) calls every handler, in subscribe order.

int main() {
  // TEST 1: subscribe and publish
  {
    EventBus b;
    std::vector<std::string> got;
    b.subscribe([&](const std::string& e) { got.push_back("1:" + e); });
    b.subscribe([&](const std::string& e) { got.push_back("2:" + e); });
    b.publish("tick");
    assert((got == std::vector<std::string>{"1:tick", "2:tick"}) &&
           "publish() should call every handler in subscribe order");
  }
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. Where do the handlers live between `subscribe` and `publish`?
2. Store each `std::function` in a container, in subscribe order.
3. A `std::vector` of handlers; `publish` loops over it and calls each.

**Watch for**
- A handler that subscribes during `publish`: `push_back` can reallocate the vector the loop is walking.
  ```cpp
  for (auto& h : handlers_) {
    h(e);  // ✗ h may subscribe: push_back invalidates the loop
  }
  ```

**Ask**
- **A handler subscribes a new handler while `publish` is running. What happens?**<br>`push_back` may reallocate the vector, which invalidates the loop's iterator and moves the `std::function` that's running. Undefined behaviour.
- **Should a handler added during publish receive the current event?**<br>A choice; most buses say no, which falls out naturally from looping over a snapshot.

</details>

---

## Step 2 — Unsubscribe, even from inside a handler (5–15 min)

**Send:**

> `subscribe` returns an id; add `unsubscribe(id)`. A handler may unsubscribe itself, or another handler, while `publish` is running.

Expected shape: `using Id = uint64_t;`, `Id subscribe(Handler)`, `void unsubscribe(Id)`.

Test to add:

```cpp
// TEST 2: unsubscribe, even from inside a handler
{
  EventBus b;
  std::vector<std::string> log;
  EventBus::Id self = 0, other = 0;
  self = b.subscribe([&](const std::string&) {
    log.push_back("self");
    b.unsubscribe(self);
    b.unsubscribe(other);
  });
  other = b.subscribe([&](const std::string&) { log.push_back("other"); });
  b.subscribe([&](const std::string&) { log.push_back("third"); });
  b.publish("1");
  b.publish("2");
  assert((log == std::vector<std::string>{"self", "third", "third"}) &&
         "unsubscribe() during publish() should skip removed handlers");
}
// END TEST 2
```

This test passes even with the use-after-free described below. Build with `-fsanitize=address` to see it.

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. What happens to the loop in `publish` when a handler erases an entry from the container it walks?
2. Loop over something that can't change underneath you, and don't let the running handler be destroyed mid-call.
3. Copy the ids first, look each one up again (skip it if gone), and copy the handler before calling it.

**Watch for**
- Erasing from the container inside the loop that walks it.
  ```cpp
  for (auto& [id, h] : handlers_) {
    h(e);  // ✗ h calls unsubscribe: erase invalidates this iterator
  }
  ```
- Calling the handler where it sits in the map (`it->second(e)`): a self-unsubscribe destroys the running `std::function` and its captures. Every test passes; AddressSanitizer reports heap-use-after-free.
  ```cpp
  auto it = handlers_.find(id);
  if (it != handlers_.end()) {
    it->second(e);  // ✗ self-unsubscribe frees the function mid-call
  }
  ```
- Not knowing what a lambda's captures are or where they live.

**Other solutions that are fine**
- Loop over a copy of the handlers: simplest; a handler removed during publish may still be called once more in this round.
- Mark and sweep (unsubscribe during publish only marks; publish erases afterwards): no copying, but needs a depth counter if a handler publishes from inside.
- `std::list` with stable iterators: erasing another handler is fine, erasing the current one still breaks the loop.
- Handlers held by `shared_ptr`: fixes the use-after-free, like copying the function.

**Ask**
- **`it->second(e)` passes the tests. Is it correct?**<br>No: if that handler unsubscribes itself, `erase` destroys the function it is running inside, and it then reads its captures from freed memory.
- **Why did the tests pass?**<br>Freed memory isn't cleared, so the old values are still there until something reuses it. That's why sanitizers matter.
- **A handler throws. What should `publish` do?**<br>A choice to make explicit: stop and propagate (later handlers miss the event), or catch, carry on, and report the errors afterwards.
- **A handler calls `publish` from inside a handler. Is that allowed?**<br>With a snapshot it works, but deep recursion is possible; some buses queue events published from inside a handler.

</details>

---

## Step 3 — An RAII subscription (15–22 min)

**Send:**

> Callers forget to unsubscribe, and then a handler runs after the object it captured is gone. Make that hard to get wrong.

Expected shape: `[[nodiscard]] Subscription subscribe(Handler)`, where `EventBus::Subscription` is move-only, default-constructible, unsubscribes in its destructor, and is safe if the bus is destroyed first.

Replace the step 1 and step 2 tests with this one: `subscribe` now returns a `[[nodiscard]]` `Subscription`, and there is no `unsubscribe(id)`. It also adds the RAII tests.

```cpp
// TEST 3: an RAII subscription
{
  {
    // the step 1 test, keeping each Subscription alive
    EventBus b;
    std::vector<std::string> got;
    auto s1 = b.subscribe([&](const std::string& e) { got.push_back("1:" + e); });
    auto s2 = b.subscribe([&](const std::string& e) { got.push_back("2:" + e); });
    b.publish("tick");
    assert((got == std::vector<std::string>{"1:tick", "2:tick"}) &&
           "publish() should call every handler in subscribe order");
  }
  {
    // the step 2 test, unsubscribing by resetting a Subscription
    EventBus b;
    std::vector<std::string> log;
    EventBus::Subscription self, other;
    other = b.subscribe([&](const std::string&) { log.push_back("other"); });
    self = b.subscribe([&](const std::string&) {
      log.push_back("self");
      self.reset();
      other.reset();
    });
    auto third = b.subscribe([&](const std::string&) { log.push_back("third"); });
    b.publish("1");
    b.publish("2");
    assert((log == std::vector<std::string>{"other", "self", "third", "third"}) &&
           "unsubscribing during publish() should be safe and stop later publishes");
  }
  {
    EventBus b;
    std::vector<std::string> got;
    {
      auto s = b.subscribe([&](const std::string& e) { got.push_back(e); });
      b.publish("a");
    }  // subscription dropped
    b.publish("b");
    assert((got == std::vector<std::string>{"a"}) &&
           "dropping the Subscription should unsubscribe its handler");

    EventBus::Subscription outlives;
    {
      EventBus tmp;
      outlives = tmp.subscribe([](const std::string&) {});
    }
  }  // bus destroyed first; subscription's destructor is still safe
}
// END TEST 3
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. Which object's lifetime should decide when the handler goes away?
2. RAII: hand back an object whose destructor unsubscribes; make it move-only so exactly one owner does it.
3. Hold a `weak_ptr` to the bus's state plus the id; the destructor locks it and removes the id if the bus still exists.

**Watch for**
- A raw pointer to the bus inside `Subscription`: it dangles when the bus is destroyed first.
  ```cpp
  class Subscription {
    EventBus* bus_;  // ✗ dangles if the bus dies first
    ~Subscription() {
      bus_->unsubscribe(id_);
    }
  ```
- A move that doesn't empty the source: the moved-from `Subscription` unsubscribes too.
  ```cpp
  Subscription(Subscription&& o) noexcept : s_(o.s_), id_(o.id_) {}  // ✗ o still unsubscribes id_
  ```

**Ask**
- **A class captures `this` in its handler and stores the `Subscription` as a member. Where should the member go?**<br>Last, so it's destroyed first (members are destroyed in reverse order of declaration) and the handler can't run while the other members are being torn down.
- **Why `weak_ptr` to the bus, not a raw pointer?**<br>A `Subscription` can outlive the bus; with a `weak_ptr` its destructor finds the bus gone and does nothing.

</details>

---

## Extra — `publish` and `subscribe` from many threads

Test to add:

```cpp
#include <atomic>
#include <thread>

// TEST EXTRA: publish and subscribe from many threads
{
  EventBus b;
  std::atomic<long> total{0};
  auto keep = b.subscribe([&](const std::string&) { ++total; });
  std::vector<std::thread> ts;
  for (int t = 0; t < 4; ++t) {
    ts.emplace_back([&] {
      for (int i = 0; i < 1000; ++i) {
        b.publish("x");
        // subscribe and unsubscribe while others publish
        auto temp = b.subscribe([](const std::string&) {});
      }
    });
  }
  for (auto& t : ts) {
    t.join();
  }
  assert(total == 4000 && "publish() should reach the handler once per call across threads");
}
// END TEST EXTRA
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. Which part of `publish` actually needs the lock?
2. Only reading the handler set needs it; calling the handlers must happen without it.
3. Take a snapshot under the lock; `subscribe` and unsubscribe copy the map, change the copy and swap it in.

**Watch for**
- Calling handlers while holding a lock.
  ```cpp
  std::lock_guard lk(m_);
  for (auto& [id, h] : handlers_) {
    h(e);  // ✗ a handler re-entering the bus deadlocks
  }
  ```

**Ask**
- **Why not just hold the lock while calling the handlers?**<br>A handler that subscribes, unsubscribes or publishes would try to take the same lock: deadlock (or undefined behaviour with a non-recursive mutex). Holding it also serialises every publisher.
- **After `unsubscribe()` returns, can another thread still call that handler?**<br>Yes, if it took its snapshot just before. The real fix is making unsubscribe wait for publishes already in flight.

</details>

---

## Solution

[`solution.cpp`](solution.cpp): one class per step (`BusA`, `BusB`, `Bus`), templated on the event type and tested with `std::string` events; `Bus` also covers the extra.

- **Step 1:** a vector of `std::function`; `publish` calls each.
- **Step 2:** a `std::map<Id, handler>`; `publish` walks a copy of the ids and copies each handler before calling it.
- **Step 3:** a move-only `Subscription` holding a `weak_ptr` to the bus's state and an id.
- **Extra:** copy-on-write map; `publish` snapshots under the lock and calls handlers without it.

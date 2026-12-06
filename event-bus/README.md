# Event Bus

Changing a container while you loop over it, and RAII subscriptions. About 25 minutes.

| Step | Ask for | Minutes |
| --- | --- | --- |
| 1 | `subscribe` and `publish` | 0–5 |
| 2 | `unsubscribe(id)`, including from inside a handler during `publish` | 5–15 |
| 3 | An RAII `Subscription` that unsubscribes on destruction | 15–22 |
| Extra | `publish` and `subscribe` from many threads | spare time |

---

## 1. Send this

> Write an event bus. Code subscribes a handler; `publish(event)` calls every handler that's subscribed. Make the test in `main()` pass, and add tests as you go.

Build and run: `clang++ -std=c++20 -pthread starter.cpp && ./a.out`. No output means every `assert` passed.

```cpp
#include <cassert>
#include <functional>
#include <string>
#include <vector>

class EventBus {
 public:
  using Handler = std::function<void(const std::string&)>;
  // Every handler subscribed so far is called on each publish.
  void subscribe(Handler h) { (void)h; }        // TODO
  void publish(const std::string& e) { (void)e; }  // TODO
};

// ---- Tests ----
int main() {
  EventBus b;
  std::vector<std::string> got;
  b.subscribe([&](const std::string& e) { got.push_back("1:" + e); });
  b.subscribe([&](const std::string& e) { got.push_back("2:" + e); });
  b.publish("tick");
  assert((got == std::vector<std::string>{"1:tick", "2:tick"}));
}
```

---

## 2. Then send these, one at a time

### Step 2: unsubscribe, even from inside a handler

> `subscribe` returns an id; add `unsubscribe(id)`. A handler may unsubscribe itself, or another handler, while `publish` is running.

Expected shape: `using Id = uint64_t;`, `Id subscribe(Handler)`, `void unsubscribe(Id)`.

Test to add:

```cpp
{
  EventBus b;
  std::vector<std::string> log;
  EventBus::Id self = 0, other = 0;
  self = b.subscribe([&](const std::string&) { log.push_back("self"); b.unsubscribe(self); b.unsubscribe(other); });
  other = b.subscribe([&](const std::string&) { log.push_back("other"); });
  b.subscribe([&](const std::string&) { log.push_back("third"); });
  b.publish("1");
  b.publish("2");
  assert((log == std::vector<std::string>{"self", "third", "third"}));
}
```

This test passes even with the use-after-free described below. Build with `-fsanitize=address` to see it.

### Step 3: an RAII subscription

> Callers forget to unsubscribe, and then a handler runs after the object it captured is gone. Make that hard to get wrong.

Expected shape: `[[nodiscard]] Subscription subscribe(Handler)`, where `EventBus::Subscription` is move-only, default-constructible, unsubscribes in its destructor, and is safe if the bus is destroyed first.

Tests to add:

```cpp
{
  EventBus b;
  std::vector<std::string> got;
  {
    auto s = b.subscribe([&](const std::string& e) { got.push_back(e); });
    b.publish("a");
  }  // subscription dropped
  b.publish("b");
  assert((got == std::vector<std::string>{"a"}));

  EventBus::Subscription outlives;
  { EventBus tmp; outlives = tmp.subscribe([](const std::string&) {}); }
}  // bus destroyed first; subscription's destructor is still safe
```

---

## 3. Solution

[`solution.cpp`](solution.cpp): one class per step (`BusA`, `BusB`, `Bus`), templated on the event type and tested with `int` and `std::string` events; `Bus` also covers the extra. The tests above are adapted to the starter's `EventBus` with string events.

- **Step 1:** a `std::vector<std::function<...>>`; `publish` loops and calls each.
- **Step 2:** a `std::map<Id, handler>`. `publish` copies the ids first, looks each up again (skipping any removed earlier in this publish), and **copies the handler before calling it**. Calling `it->second(e)` in place is a use-after-free when the handler unsubscribes itself: `erase` destroys the `std::function`, and its captures, while it is still running.
- **Step 3:** a move-only `Subscription` holding a `weak_ptr` to the bus's state and an id. Its destructor locks the `weak_ptr` and removes the id if the bus still exists.
- **Extra:** copy-on-write. `subscribe` and unsubscribe lock, copy the map, change the copy and swap it in. `publish` takes a snapshot under the lock and calls handlers without it.

Other designs that are fine:

| Design | Trade-off |
| --- | --- |
| Loop over a copy of the ids (solution) | Handlers removed during publish are skipped; handlers added during publish wait for the next one |
| Loop over a copy of the handlers | Simplest; a handler removed during publish may still be called once more in this round |
| Mark and sweep: unsubscribe during publish only marks; publish erases afterwards | No copying, but needs a depth counter if a handler publishes again from inside |
| `std::list` with stable iterators | Erasing another handler is fine, erasing the current one still breaks the loop |

---

## 4. What you may run into

**Common mistakes**
- Erasing from the container inside the loop that walks it.
- Calling the handler where it sits in the map (`it->second(e)`). Every test passes, because freed memory keeps its old bytes until reused; AddressSanitizer reports heap-use-after-free.
- Calling handlers while holding a lock.
- Not knowing what a lambda's captures are or where they live.

**Questions and answers**
- *A handler subscribes a new handler while step 1's `publish` is running. What happens?* `push_back` may reallocate the vector, which invalidates the loop's iterator and moves the `std::function` that's running. Undefined behaviour.
- *Should a handler added during publish receive the current event?* A choice; most buses say no, which falls out naturally from looping over a snapshot.
- *`it->second(e)` passes the tests. Is it correct?* No: if that handler unsubscribes itself, `erase` destroys the function it is running inside, and it then reads its captures from freed memory.
- *Why did the tests pass?* Freed memory isn't cleared, so the old values are still there until something reuses it. That's why sanitizers matter.
- *A handler throws. What should `publish` do?* A choice to make explicit: stop and propagate (later handlers miss the event), or catch, carry on, and report the errors afterwards.
- *A handler calls `publish` from inside a handler. Is that allowed?* With a snapshot it works, but deep recursion is possible; some buses queue events published from inside a handler.
- *A class captures `this` in its handler and stores the `Subscription` as a member. Where should the member go?* Last, so it's destroyed first (members are destroyed in reverse order of declaration) and the handler can't run while the other members are being torn down.
- *Why `weak_ptr` to the bus, not a raw pointer?* A `Subscription` can outlive the bus; with a `weak_ptr` its destructor finds the bus gone and does nothing.
- *Why not just hold the lock while calling the handlers?* A handler that subscribes, unsubscribes or publishes would try to take the same lock: deadlock (or undefined behaviour with a non-recursive mutex). Holding it also serialises every publisher.
- *After `unsubscribe()` returns, can another thread still call that handler?* Yes, if it took its snapshot just before. The real fix is making unsubscribe wait for publishes already in flight.

**Extras, if there's time**
- Many threads publishing, subscribing and unsubscribing at once (in the solution): snapshot under the lock, call handlers without it, copy-on-write for changes.

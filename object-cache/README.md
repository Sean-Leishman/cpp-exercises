# Object Cache

Ownership and concurrency: `shared_ptr`, `weak_ptr`, loading each key once. About 25 minutes.

| Step | Ask for | Minutes |
| --- | --- | --- |
| 1 | Load each key once and share it | 0–8 |
| 2 | Free objects nobody uses any more | 8–15 |
| 3 | Many threads call `get()` at once: one lock, still load each key once | 15–22 |
| Extra | Don't block other keys while loading | 22–30 |
| Extra | An LRU; caching failures; a loader that calls `get()` on its own key | spare time |

Build and run: `clang++ -std=c++20 -pthread starter.cpp && ./a.out`. No output means every `assert` passed.

---

## Step 1 — Load each key once and share it (0–8 min)

**Send:**

> Loading an object is expensive: think of parsing a file's metadata. Many parts of the program ask for the same key and only read the result. Write `get(key, loader)` that loads each key once and gives everyone the same object. Make the test in `main()` pass, and add tests as you go.

**Starter file** (send with the prompt):

```cpp
#include <cassert>
#include <functional>
#include <memory>
#include <string>

// TODO: write a class Cache with get(key, load).
// Loading is expensive (think: parse a file). Many parts of the program ask for the same key
// and only read the result: load each key once and hand everyone the same object.
// What get() returns is your choice.

int main() {
  // TEST 1: load once
  int loads = 0;
  auto load = [&](const std::string& k) {
    ++loads;
    return "data:" + k;
  };
  Cache c;
  c.get("x", load);
  c.get("x", load);
  assert(loads == 1 && "get() should load a key only once");
  // TODO: once you have chosen what get() returns, check it holds "data:x"
  // and that both calls give you the same object.
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}
```

What `get()` returns is their call. Once it works, have them fill in the TODO in the test; their check shows the choice, and the first question under **Ask** is the follow-up.

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. What does the second `get("x")` need to find that the first call left behind?
2. Keep each loaded object, keyed by `key`, and hand out pointers to it.
3. A map from key to `shared_ptr<const V>`: return the stored pointer on a hit, load and store on a miss.

**Watch for**
- Returning a reference into the map: fine for this step, but it dangles once entries can be removed, which step 2 needs.
  ```cpp
  const std::string& get(const std::string& key, const Loader& load) {
    auto it = m_.find(key);
    if (it == m_.end()) {
      it = m_.emplace(key, load(key)).first;
    }
    return it->second;  // ✗ dangles once the entry is erased
  ```
- Returning `V` by value: copies the expensive object on every call.
  ```cpp
  std::string get(const std::string& key, const Loader& load) {  // ✗ copies the object every call
  ```

**Ask**
- **Why return `shared_ptr<const V>` rather than a `V` or a `V&`?**<br>`V` copies the expensive object every time; `V&` dangles if the cache removes the entry. `shared_ptr` shares one object and keeps it alive while anyone uses it, and `const` lets several threads read it at once without a data race.
- **What's wrong with this cache after a day of running?**<br>Nothing is ever freed: memory only grows.

</details>

---

## Step 2 — Free what nobody uses (8–15 min)

**Send:**

> The cache shouldn't keep objects alive by itself. When nobody holds an object any more, it should go.

Expected shape: `size_t entries() const` for the test.

Test to add (uses `loads` and `load` from the top of `main()`):

```cpp
// TEST 2: free what nobody uses
{
  loads = 0;
  Cache c;
  {
    auto a = c.get("x", load);
    auto b = c.get("x", load);
    assert(&*a == &*b && loads == 1 &&
           "get() should share one object while a caller still holds it");
  }
  auto again = c.get("x", load);  // everyone let go: loaded again
  assert(loads == 2 && *again == "data:x" && c.entries() == 1 &&
         "get() should reload once every holder has released the object");
}
// END TEST 2
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. Which smart pointer lets you find an object without keeping it alive?
2. Store `weak_ptr` in the map and `lock()` it on a hit.
3. If `lock()` gives null, erase the stale entry and load again.

**Watch for**
- Expired entries pile up for keys nobody asks for again.

**Other solutions that are fine**
- Fixed-size LRU of `shared_ptr`s: keeps recently used objects warm with nobody holding them; needs a size limit and eviction policy.
- Weak map plus a small LRU of strong references: shares everything in use and keeps the hottest few warm.
- Custom deleter that erases the entry: no stale entries, but runs on whichever thread drops the last reference, needs the cache's lock, and must cope with the cache already being gone.

**Ask**
- **Expired entries stay in the map until someone asks for that key again. Does that matter?**<br>For many keys never asked for again, yes: the map fills with dead entries. Clean up on lookup, with a periodic sweep, or with a deleter that erases the entry.
- **The objects were made with `make_shared`. When is their memory actually freed?**<br>Object and control block share one allocation: the object dies with the last `shared_ptr`, but the memory goes only with the last `weak_ptr`, and the cache holds one until the entry is erased.
- **When would you choose LRU instead?**<br>When the same keys come back after short gaps with nobody holding them in between, so freeing immediately means loading again and again.

</details>

---

## Step 3 — Many threads, load once (15–22 min)

**Send:**

> Now many threads call `get()` at once. Make it safe, and two threads asking for the same missing key should still cause one load, not two. Keep it simple.

Test to add:

```cpp
#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

// TEST 3: many threads, load once
{
  Cache c;
  std::atomic<int> n{0};
  auto slow = [&](const std::string& k) {
    ++n;
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    return "data:" + k;
  };
  std::vector<decltype(c.get("x", slow))> got(8);
  {
    std::vector<std::jthread> ts;
    for (int i = 0; i < 8; ++i) {
      ts.emplace_back([&, i] { got[i] = c.get("x", slow); });
    }
  }  // all joined
  assert(n == 1 && "get() should run the loader once for concurrent callers of a key");
  for (auto& g : got) {
    assert(&*g == &*got[0] && "get() should hand every concurrent caller the same object");
  }
}
// END TEST 3
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. Two threads run `get()` at the same moment: which data do they both touch?
2. The map is shared: guard every access to it, hits included, with one mutex.
3. A `std::mutex` member and a `std::lock_guard` at the top of `get()` and `entries()`; hold it through the load.

**Watch for**
- Locking only the miss path: a hit still reads the map while another thread inserts.
  ```cpp
  if (auto it = m_.find(k); it != m_.end()) {  // ✗ unlocked read races with inserts
  ```
- Unlocking before the load: two threads that miss the same key both load it.
  ```cpp
  lk.unlock();
  auto p = std::make_shared<const V>(load(k));  // ✗ both missed: loads twice
  ```
- `entries()` is `const`, so it can't lock a plain member mutex.
  ```cpp
  std::mutex mu_;  // ✗ needs `mutable` for the const entries() to lock it
  ```

**Other solutions that are fine**
- `std::scoped_lock` or `std::unique_lock` instead of `std::lock_guard`: same thing here.

**Ask**
- **What does holding the lock during the load cost?**<br>A slow load makes every caller wait, even for keys already cached. Fixing that is the next part.
- **Why lock the hit path too?**<br>Reading an `unordered_map` while another thread inserts is a data race: an insert can rehash and move buckets.
- **What happens if the loader calls `get()` itself?**<br>It locks a mutex it already holds: a deadlock (undefined behaviour for `std::mutex`).

</details>

---

## Extra — Don't block other keys while one is loading

**Send:**

> A load can take seconds, and right now it makes every other caller wait, even for keys already cached. Do the load without holding the lock, still loading each key once. If a load throws, every caller waiting for it should get the error, and the next call should try again.

Test to add (uses `load` from the top of `main()`):

```cpp
#include <stdexcept>

// TEST EXTRA: don't block other keys while one is loading
{
  Cache c;
  auto y = c.get("y", load);
  auto very_slow = [&](const std::string& k) {
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    return "data:" + k;
  };
  std::thread loader([&] { c.get("x", very_slow); });
  // give the slow load time to start
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  auto start = std::chrono::steady_clock::now();
  auto again = c.get("y", load);
  auto waited = std::chrono::steady_clock::now() - start;
  loader.join();
  assert(&*again == &*y && waited < std::chrono::milliseconds(150) &&
         "get() of a cached key should not wait for another key's load");

  // a failed load reaches every waiting caller, and the next get() retries
  std::atomic<int> errors{0};
  auto failing = [](const std::string&) -> std::string {
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    throw std::runtime_error("disk error");
  };
  {
    std::vector<std::jthread> ts;
    for (int i = 0; i < 4; ++i) {
      ts.emplace_back([&] {
        try {
          c.get("bad", failing);
        } catch (const std::runtime_error&) {
          ++errors;
        }
      });
    }
  }  // all joined
  assert(errors == 4 && "get() should rethrow the loader's error to every waiting caller");
  assert(*c.get("bad", load) == "data:bad" &&
         "get() should retry the load after a failed attempt");
}
// END TEST EXTRA
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. While one thread loads a key, what should a second thread that misses the same key do?
2. Leave a "loading" marker that others can wait on, and do the load without holding the lock.
3. Put a `shared_future` in a second map; the loader fulfils its `promise`, waiters copy the future, unlock and `get()` it.

**Watch for**
- Keeping step 3's lock across the load: the test above fails, because the cached key waits for the slow load.
  ```cpp
  std::lock_guard lk(m_);
  Ptr v = std::make_shared<const V>(load(k));  // ✗ slow load blocks every other key
  ```
- Unlocking while loading with no marker: two threads that miss the same key both load it.
  ```cpp
  lk.unlock();  // ✗ no marker: the next miss loads too
  Ptr v = std::make_shared<const V>(load(k));
  lk.lock();
  ready_[k] = v;
  ```
- A failed load that leaves its marker in place, or never wakes its waiters.
  ```cpp
  loading_.emplace(k, promise.get_future().share());
  lk.unlock();
  Ptr v = std::make_shared<const V>(load(k));  // ✗ a throw skips erase and set_exception
  ```

**Other solutions that are fine**
- A mutex per key: an extra map of mutexes, and you must decide when to delete them.
- A condition variable with a "loading" flag per entry instead of a future.
- Sharding into N maps, each with its own lock: less contention, but still needs one of the above to load once.

**Ask**
- **Why not hold the lock while loading? It's much simpler.**<br>The load is the slow part; holding the lock makes every thread wait, even for cached keys.
- **What if the load throws?**<br>Set the exception on the promise so every waiter rethrows it, and remove the marker so the next call retries instead of waiting on a failed load forever.

</details>

---

## Extra — If there's time

**Send:**

> Pick one: replace the weak map with an LRU of strong references; decide whether a failed load should be cached; or make the loader for key X call `get(X)` itself and see what happens.

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. LRU: which operations must be O(1)? Lookup, move-to-front, evict the oldest.
2. LRU: one structure keeps recency order, another finds an entry by key.
3. LRU: a `std::list` in recency order plus an `unordered_map` from key to list iterator.

**Watch for**
- A loader that calls `get()` on its own key waits on its own future forever: a deadlock.
  ```cpp
  c.get("x", [&](const std::string& k) {
    return *c.get(k, load);  // ✗ waits on its own loading marker
  });
  ```

**Ask**
- **Should a failure be cached?**<br>Sometimes: caching "this key doesn't exist" briefly (a negative cache) stops a flood of retries for a missing file.
- **How would you detect a loader calling `get()` on its own key?**<br>Store the loading thread's id with the marker and check it before waiting.

</details>

---

## Solution

[`solution.cpp`](solution.cpp): one class per step (`CacheA`, `CacheB`, `LockedCache`) plus the extra (`ConcurrentCache`), templated on key and value, all tested in its `main()`.

- **Step 1:** a map of `shared_ptr<const V>`; nothing is ever freed.
- **Step 2:** a map of `weak_ptr<const V>`; `lock()` on a hit, erase and reload if expired.
- **Step 3:** one `std::mutex` held for all of `get()`, load included; `mutable` so `entries()` can lock it.
- **Extra:** a `shared_future` "loading" marker; load outside the lock; on a throw, erase the marker and `set_exception`.

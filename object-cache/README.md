# Object Cache

Ownership and concurrency: `shared_ptr`, `weak_ptr`, loading each key once. About 25 minutes.

| Step | Ask for | Minutes |
| --- | --- | --- |
| 1 | Load each key once and share it | 0–8 |
| 2 | Free objects nobody uses any more | 8–15 |
| 3 | Many threads call `get()` at once; still load each key once | 15–25 |
| Extra | An LRU; caching failures; a loader that calls `get()` on its own key | spare time |

---

## 1. Send this

> Loading an object is expensive: think of parsing a file's metadata. Many parts of the program ask for the same key and only read the result. Write `get(key, loader)` that loads each key once and gives everyone the same object. Make the test in `main()` pass, and add tests as you go.

Build and run: `clang++ -std=c++20 -pthread starter.cpp && ./a.out`. No output means every `assert` passed.

```cpp
#include <cassert>
#include <functional>
#include <memory>
#include <string>

// Loading is expensive (think: parse a file). Many parts of the program ask for
// the same key and only read the result.
class Cache {
 public:
  using Loader = std::function<std::string(const std::string&)>;
  std::shared_ptr<const std::string> get(const std::string& key, const Loader& load) {
    (void)key;
    return std::make_shared<const std::string>(load(key));  // TODO: don't load twice
  }
};

// ---- Tests ----
int main() {
  int loads = 0;
  auto load = [&](const std::string& k) { ++loads; return "data:" + k; };
  Cache c;
  auto a = c.get("x", load);
  auto b = c.get("x", load);
  assert(*a == "data:x" && a == b && loads == 1);  // same object, loaded once
}
```

---

## 2. Then send these, one at a time

### Step 2: free what nobody uses

> The cache shouldn't keep objects alive by itself. When nobody holds an object any more, it should go.

Expected shape: `size_t entries() const` for the test.

Test to add (uses `loads` and `load` from the top of `main()`; the solution's class is `CacheB<std::string, std::string>`):

```cpp
loads = 0;
{
  Cache c;
  {
    auto a = c.get("x", load);
    auto b = c.get("x", load);
    assert(a.get() == b.get() && loads == 1);  // shared while in use
  }
  auto again = c.get("x", load);               // everyone let go: loaded again
  assert(loads == 2 && *again == "data:x" && c.entries() == 1);
}
```

### Step 3: many threads, load once

> Now many threads call `get()` at once. Two threads asking for the same missing key should cause one load, not two.

Tests to add (the solution's class is `ConcurrentCache<std::string, std::string>`):

```cpp
#include <atomic>
#include <chrono>
#include <stdexcept>
#include <thread>
#include <vector>

{
  Cache c;
  std::atomic<int> n{0};
  auto slow = [&](const std::string& k) {
    ++n;
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    return "data:" + k;
  };
  std::vector<std::shared_ptr<const std::string>> got(8);
  std::vector<std::thread> ts;
  for (int i = 0; i < 8; ++i) ts.emplace_back([&, i] { got[i] = c.get("x", slow); });
  for (auto& t : ts) t.join();
  assert(n == 1);                                     // eight threads, one load
  for (auto& g : got) assert(g.get() == got[0].get());

  std::atomic<int> attempts{0};
  auto failing = [&](const std::string&) -> std::string {
    ++attempts;
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    throw std::runtime_error("disk error");
  };
  std::atomic<int> errors{0};
  ts.clear();
  for (int i = 0; i < 4; ++i)
    ts.emplace_back([&] { try { c.get("bad", failing); } catch (const std::runtime_error&) { ++errors; } });
  for (auto& t : ts) t.join();
  assert(errors == 4);                                // every caller sees the error
  assert(*c.get("bad", load) == "data:bad");          // and a later call retries
}
```

---

## 3. Solution

[`solution.cpp`](solution.cpp): one class per step (`CacheA`, `CacheB`, `ConcurrentCache`), templated on key and value, all tested in its `main()`.

- **Step 1:** `unordered_map<K, shared_ptr<const V>>`; return the stored pointer on a hit, load and store on a miss. Nothing is ever freed.
- **Step 2:** store `weak_ptr<const V>` instead. On a hit, `lock()`: if it works, share it; if it's expired, erase the stale entry and load again.
- **Step 3:** the first thread to miss puts a "loading" marker (a `shared_future`) in a second map and loads **without holding the lock**. Threads that miss the same key copy the future, unlock and wait on it. On success, store the result and erase the marker; if the loader throws, erase the marker and `set_exception`, so every waiter rethrows and a later call retries.

Other designs that are fine: for step 2, a fixed-size LRU of `shared_ptr`s (keeps recently used objects warm even when nobody holds them; needs a size limit), both a weak map and a small LRU of strong references, or a custom deleter that removes the entry when the object dies (no stale entries, but it runs on whichever thread drops the last reference, needs the cache's lock, and must cope with the cache already being destroyed). For step 3, a mutex per key (an extra map of mutexes, and when do you delete them?), a condition variable with a "loading" flag per entry instead of a future, or sharding the cache into N maps each with its own lock (less contention, but still needs one of the above to load once).

---

## 4. What you may run into

**Common mistakes**
- Returning a reference into the map: it dangles once the entry is removed.
- Returning `V` by value: copies the expensive object on every call.
- Holding the lock across the load: correct, but a slow load blocks every other key, including ones already cached.
- Unlocking while loading with no marker: two threads that miss the same key both load it.
- A failed load that leaves its marker in place, or never wakes its waiters.

**Questions and answers**
- *Why return `shared_ptr<const V>` rather than a `V` or a `V&`?* `V` copies the expensive object every time; `V&` dangles if the cache removes the entry. `shared_ptr` shares one object and keeps it alive while anyone uses it, and `const` means several threads can read it at once without a data race.
- *What's wrong with the step 1 cache after a day of running?* Nothing is ever freed: memory only grows.
- *Expired entries stay in the map until someone asks for that key again. Does that matter?* For many keys never asked for again, yes: the map fills with dead entries. Clean up on lookup, with a periodic sweep, or with a deleter that erases the entry.
- *The objects were made with `make_shared`. When is their memory actually freed?* `make_shared` puts the object and control block in one allocation. The object is destroyed when the last `shared_ptr` goes, but the memory is freed only when the last `weak_ptr` goes too, and the cache holds one. So an expired entry keeps the whole object's memory until it's erased.
- *When would you choose LRU instead?* When the same keys come back after short gaps with nobody holding them in between, so freeing immediately means loading again and again.
- *Why not hold the lock while loading? It's much simpler.* The load is the slow part; holding the lock makes every thread wait, even for cached keys.
- *What if the load throws?* Set the exception on the promise so every waiter's `get()` rethrows it, and remove the marker so the next call tries again instead of waiting on a failed load forever.

**Extras, if there's time**
- Implement the LRU: a `std::list` in recency order plus an `unordered_map` from key to list iterator, for O(1) lookup, move-to-front and eviction.
- Should a failure be cached? Sometimes: caching "this key doesn't exist" briefly (a negative cache) stops a flood of retries for a missing file.
- The loader for key X calls `get(X)` itself: it waits on its own future forever. Detecting it needs the loading thread's id stored with the marker.

# Rate Limiter

Time and memory trade-offs: token bucket, per-client eviction, sharding. About 20 minutes.

| Step | Ask for | Minutes |
| --- | --- | --- |
| 1 | One limiter | 0–7 |
| 2 | One limit per client, without memory growing forever | 7–14 |
| 3 | Compare with an exact sliding window | 14–18 |
| Extra | Many threads | spare time |

Build and run: `clang++ -std=c++20 -pthread starter.cpp && ./a.out`. No output means every `assert` passed.

---

## Step 1 — One limiter (0–7 min)

**Send:**

> Write a rate limiter. `allow(now)` returns true if a request may go ahead. Allow bursts of up to `burst` requests, refilling at `rate` requests per second. Time is a number of milliseconds we pass in. Make the test in `main()` pass, and add tests as you go.

**Starter file** (send with the prompt):

```cpp
#include <cassert>
#include <cstdint>

// TODO: write a class RateLimiter(rate_per_sec, burst) with allow(now).
// Allow bursts of up to `burst` requests, refilling at `rate_per_sec` per second.
// `now` is in milliseconds and passed in by the tests; there is no real clock.

int main() {
  // TEST 1: one limiter
  // 10 per second, bursts of 3
  RateLimiter r(10, 3);
  assert(r.allow(0) && r.allow(0) && r.allow(0) &&
         "allow() should permit a burst of 3 requests at once");
  assert(!r.allow(0) && "allow() should refuse once the burst is used up");
  assert(!r.allow(50) && "allow() should refuse while only half a request has refilled");
  assert(r.allow(100) && "allow() should permit again once a request refills after 100 ms");
  assert(r.allow(1000) && r.allow(1000) && r.allow(1000) && !r.allow(1000) &&
         "allow() should cap refilled requests at the burst size of 3");
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. What do you need to remember between calls to know whether a request may go ahead?
2. Keep a token count and the time of the last call; work out the refill from the time that has passed.
3. On each call add `elapsed * rate` tokens, cap at `burst`, then spend one if there is at least one.

**Watch for**
- A sleeping thread or timer per limiter to add tokens.
  ```cpp
  refill_ = std::thread([this] {  // ✗ a thread per limiter, forever
    for (;;) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      tokens_ += 1;
    }
  });
  ```
- Using the wall clock instead of a monotonic one.
  ```cpp
  auto now = std::chrono::system_clock::now();  // ✗ wall clock can jump backwards
  r.allow(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count());
  ```

**Other solutions that are fine**
- Fixed window, counting requests per whole second: simplest, but allows twice the limit around a boundary (a full window at 0.99 s and again at 1.01 s).
- Sliding window log, keeping every request time: exact, but memory grows with the limit.
- Sliding window counter, weighting the previous window's count: close to exact with two numbers.
- Leaky bucket, queueing requests and releasing them at a fixed rate: smooths output instead of rejecting, but adds a queue and latency.

**Ask**
- **Why not a timer that adds a token every 100 ms?**<br>A timer per limiter costs a thread or timer wheel entry each. Computing the refill from the elapsed time when a request arrives gives the same answer with no background work.
- **What if `now` goes backwards?**<br>Tokens shrink and could go negative. Use a monotonic clock (`std::chrono::steady_clock`, never the wall clock), and ignore negative elapsed time defensively.
- **Is `double` a good type for the tokens?**<br>Fine here, but rounding can lose or gain tiny amounts over millions of calls. Integer micro-tokens avoid it.
- **How do you test this without sleeping?**<br>Pass the time in, as the tests do, so tests are instant and repeatable.

</details>

---

## Step 2 — One bucket per client (7–14 min)

**Send:**

> Each client gets its own limit. There are millions of clients, and most come and go.

Expected shape: a new class `PerClientLimiter(rate, burst)` with `bool allow(const std::string& client, Time now)`, `size_t evict_idle(Time now)` (drops clients that are safe to forget, returns how many) and `size_t clients()`.

Test to add:

```cpp
#include <string>

// TEST 2: one bucket per client
{
  PerClientLimiter l(1, 1);
  assert(l.allow("a", 0) && !l.allow("a", 0) && l.allow("b", 0) &&
         "allow() should keep each client's budget separate");
  assert(l.clients() == 2 && "clients() should count both clients seen so far");
  assert(l.evict_idle(500) == 0 &&
         "evict_idle() should keep clients whose buckets have not refilled");
  assert(l.evict_idle(1000) == 2 &&
         "evict_idle() should forget clients whose buckets are full again");
  assert(l.allow("a", 1000) &&
         "allow() should treat an evicted client as new with a full bucket");
}
// END TEST 2
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. Which clients could you forget without changing any future answer?
2. What does a brand-new client's bucket look like?
3. A map from client to bucket, created full with `try_emplace`; `evict_idle` erases every bucket that has refilled completely.

**Watch for**
- A per-client map that only ever grows.
- `operator[]` on the map: it needs a default constructor and would build a bucket with no rate.
  ```cpp
  return buckets_[client].allow(now);  // ✗ default-constructs a bucket with no rate
  ```

**Other solutions that are fine**
- An LRU list ordered by last request, evicting from the old end: no full sweep of millions of entries.
- A timer wheel by idle time: also avoids the full sweep.

**Ask**
- **Which clients can you safely forget?**<br>Any whose bucket has refilled completely: a new bucket starts full, so recreating it later behaves exactly the same.
- **`try_emplace` or `operator[]`?**<br>`try_emplace` constructs in place with arguments, only if the key is missing.
- **What's the memory cost per client?**<br>The key string, the bucket (two doubles and a time), and the hash node: roughly 64–100 bytes.

</details>

---

## Step 3 — Compare with an exact sliding window (14–18 min)

**Send:**

> Write a limiter that allows at most `limit` requests in any window of `window` ms. Then compare it with the bucket: a million clients, each allowed 1,000 requests a minute. Which would you use?

Expected shape: `SlidingWindow(size_t limit, Time window)` with `bool allow(Time now)`.

Test to add:

```cpp
// TEST 3: exact sliding window
{
  SlidingWindow w(2, 1000);
  assert(w.allow(0) && w.allow(10) && !w.allow(999) &&
         "allow() should refuse a third request inside the 1000 ms window");
  assert(w.allow(1000) && "allow() should permit once the oldest request leaves the window");
}
// END TEST 3
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. What must you remember to count the requests in the last `window` ms exactly?
2. Keep recent request times, oldest first, and drop those that have left the window.
3. A `std::deque<Time>`: pop from the front while too old, refuse if `limit` remain, else push `now`.

**Watch for**
- The window edge: a request exactly `window` ms after the oldest must be allowed.
  ```cpp
  while (!times_.empty() && times_.front() < now - window_) {  // ✗ keeps one exactly window_ old
    times_.pop_front();
  }
  ```

**Ask**
- **A million clients, each allowed 1,000 requests a minute. Bucket or window?**<br>The window stores up to 1,000 times per client, about 8 KB each and 8 GB in total; the bucket needs about 24 bytes per client. Exactness rarely matters enough to pay for that.
- **When would you need the exact one?**<br>Billing or hard contractual limits, where every request must be counted.

</details>

---

## Extra — Many threads

**Send:**

> Many threads now call `allow()` for many clients at once.

Expected shape: `ShardedLimiter(rate, burst)` with `bool allow(const std::string& client, Time now)`, safe to call from many threads.

Test to add:

```cpp
#include <string>
#include <thread>
#include <vector>

// TEST EXTRA: many threads
{
  ShardedLimiter l(1000, 100);
  std::vector<std::thread> ts;
  std::vector<int> allowed(4);
  for (int t = 0; t < 4; ++t) {
    ts.emplace_back([&, t] {
      for (int i = 0; i < 1000; ++i) {
        allowed[t] += l.allow("shared", 0) + l.allow("c" + std::to_string(t), 0);
      }
    });
  }
  for (auto& th : ts) {
    th.join();
  }
  int total = 0;
  for (int a : allowed) {
    total += a;
  }
  // "shared" gives 100 in total; each thread's own client gives 100.
  assert(total == 100 + 4 * 100 &&
         "allow() should grant each key exactly its limit across threads");
}
// END TEST EXTRA
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. What does one lock around everything cost when every core is handling requests?
2. Threads working on different clients don't need to wait for each other.
3. Hash the client to one of N shards, each a mutex plus a `PerClientLimiter`.

**Watch for**
- One lock around the whole map: correct, but it serialises every request on every core.
  ```cpp
  std::lock_guard lk(m_);  // ✗ every client on every core waits here
  return limiter_.allow(client, now);
  ```

**Ask**
- **Why shard instead of one lock?**<br>One lock serialises every request on every core. N shards, each with its own lock, let threads working on different clients run in parallel.
- **The limit must hold across ten servers. Now what?**<br>Keep the buckets in a shared store with an atomic update (Redis with a script, for example), or give each server a tenth of the limit and accept some unfairness.

</details>

---

## Solution

[`solution.cpp`](solution.cpp): one class per step (`TokenBucket`, `PerClientLimiter`, `SlidingWindow`) plus the extra (`ShardedLimiter`), all tested in its `main()`. `TokenBucket` is the tests' `RateLimiter`.

- **Step 1:** a token bucket that refills lazily from the elapsed time; no timer thread.
- **Step 2:** a map of buckets; evict any bucket that is full again, since a new one starts full.
- **Step 3:** a deque of request times; exact, but memory grows with the limit where a bucket needs two numbers.
- **Extra:** shard clients by hash over N limiters, each with its own mutex.

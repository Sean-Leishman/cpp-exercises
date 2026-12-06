# Rate Limiter

Time and memory trade-offs: token bucket, per-client eviction, sharding. About 20 minutes.

| Step | Ask for | Minutes |
| --- | --- | --- |
| 1 | One limiter | 0–7 |
| 2 | One limit per client, without memory growing forever | 7–14 |
| 3 | Compare with an exact sliding window | 14–18 |
| Extra | Many threads | spare time |

---

## 1. Send this

> Write a rate limiter. `allow(now)` returns true if a request may go ahead. Allow bursts of up to `burst` requests, refilling at `rate` requests per second. Time is a number of milliseconds we pass in. Make the test in `main()` pass, and add tests as you go.

Build and run: `clang++ -std=c++20 -pthread starter.cpp && ./a.out`. No output means every `assert` passed.

```cpp
#include <cassert>
#include <cstdint>

using Time = int64_t;  // milliseconds; tests pass "now" explicitly

// Allow bursts of up to `burst` requests, refilling at `rate_per_sec` requests per second.
class RateLimiter {
 public:
  RateLimiter(double rate_per_sec, double burst) { (void)rate_per_sec; (void)burst; }
  bool allow(Time now) { (void)now; return true; }  // TODO
};

// ---- Tests ----
int main() {
  RateLimiter r(10, 3);  // 10 per second, bursts of 3
  assert(r.allow(0) && r.allow(0) && r.allow(0));
  assert(!r.allow(0));    // burst used up
  assert(!r.allow(50));   // only half a request has refilled
  assert(r.allow(100));   // one request refilled after 100 ms
}
```

---

## 2. Then send these, one at a time

### Step 2: one bucket per client

> Each client gets its own limit. There are millions of clients, and most come and go.

Expected shape: a new class `PerClientLimiter(rate, burst)` with `bool allow(const std::string& client, Time now)`, `size_t evict_idle(Time now)` (drops clients that are safe to forget, returns how many) and `size_t clients()`.

Test to add:

```cpp
#include <string>

{
  PerClientLimiter l(1, 1);
  assert(l.allow("a", 0) && !l.allow("a", 0) && l.allow("b", 0));  // clients are separate
  assert(l.clients() == 2);
  assert(l.evict_idle(500) == 0);   // not refilled yet
  assert(l.evict_idle(1000) == 2);  // both full again: safe to forget
  assert(l.allow("a", 1000));
}
```

### Step 3: compare with an exact sliding window

> Write a limiter that allows at most `limit` requests in any window of `window` ms. Then compare it with the bucket: a million clients, each allowed 1,000 requests a minute. Which would you use?

Expected shape: `SlidingWindow(size_t limit, Time window)` with `bool allow(Time now)`.

Test to add:

```cpp
{
  SlidingWindow w(2, 1000);
  assert(w.allow(0) && w.allow(10) && !w.allow(999));
  assert(w.allow(1000));  // the request at 0 has left the window
}
```

---

## 3. Solution

[`solution.cpp`](solution.cpp): one class per step (`TokenBucket`, `PerClientLimiter`, `SlidingWindow`) plus the extra (`ShardedLimiter`), all tested in its `main()`. `TokenBucket` is the starter's `RateLimiter`.

- **Step 1:** a token bucket: `tokens_` and `last_`. On each call, refill lazily from the elapsed time, capped at `burst`; spend one token if there is at least one. No timer thread.
- **Step 2:** `unordered_map<std::string, TokenBucket>` with `try_emplace` (a new client starts full). `evict_idle` erases every bucket that has refilled completely: a new bucket starts full, so recreating it later behaves exactly the same.
- **Step 3:** a `std::deque<Time>` of request times; pop those older than the window, refuse if `limit` remain. Exact, but memory grows with the limit, where a bucket needs two numbers.
- **Extra:** shard clients by hash over N `PerClientLimiter`s, each with its own mutex, so threads on different clients rarely contend.

Other designs that are fine:

| Design | Trade-off |
| --- | --- |
| Fixed window: count requests per whole second | Simplest, but allows twice the limit around a window boundary (a full window's worth at 0.99 s and again at 1.01 s) |
| Sliding window log: keep every request time | Exact, but memory grows with the limit (step 3) |
| Sliding window counter: weight the previous window's count | Close to exact with two numbers |
| Token bucket (solution) | Two numbers, allows controlled bursts |
| Leaky bucket: queue requests and release them at a fixed rate | Smooths the output instead of rejecting, but adds a queue and latency |

---

## 4. What you may run into

**Common mistakes**
- A sleeping thread (or timer) per client to add tokens.
- A per-client map that only ever grows.
- Using the wall clock instead of a monotonic one.
- `operator[]` on the map: it needs a default constructor and would build a bucket with no rate.

**Questions and answers**
- *Why not a timer that adds a token every 100 ms?* A timer per limiter costs a thread or timer wheel entry each. Computing the refill from the elapsed time when a request arrives gives the same answer with no background work.
- *What if `now` goes backwards?* With this code, tokens shrink and could go negative. Use a monotonic clock (`std::chrono::steady_clock`, never the wall clock), and ignore negative elapsed time defensively.
- *Is `double` a good type for the tokens?* Fine here, but floating-point rounding means tiny amounts can be lost or gained over millions of calls. Integer micro-tokens avoid it.
- *How do you test this without sleeping?* Pass the time in, as the starter does, so tests are instant and repeatable.
- *Which clients can you safely forget?* Any client whose bucket has refilled completely. Nothing is lost by evicting it.
- *Sweeping millions of entries every few seconds is slow. Alternatives?* An LRU list ordered by last request (evict from the old end), or a timer wheel by idle time.
- *`try_emplace` or `operator[]`?* `try_emplace` constructs in place with arguments, only if the key is missing.
- *What's the memory cost per client?* The key string, the bucket (two doubles and a time), and the hash node: roughly 64–100 bytes.
- *A million clients, each allowed 1,000 requests a minute. Bucket or window?* The window stores up to 1,000 times per client, about 8 KB each and 8 GB in total. The bucket needs about 24 bytes per client. Exactness rarely matters enough to pay for that.
- *When would you need the exact one?* Billing or hard contractual limits, where every request must be counted.
- *Why shard instead of one lock?* One lock serialises every request on every core. N shards, each with its own lock, let threads working on different clients run in parallel.
- *The limit must hold across ten servers. Now what?* Keep the buckets in a shared store with an atomic update (Redis with a script, for example), or give each server a tenth of the limit and accept some unfairness.

**Extras, if there's time**
- Many threads, many clients (in the solution): `ShardedLimiter` hashes the client to one of 16 shards, each a mutex plus a `PerClientLimiter`.

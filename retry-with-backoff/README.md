# Retry With Backoff

Error handling and time: retries, exponential backoff with jitter, a deadline, retryable errors. About 15–20 minutes.

| Step | Ask for | Minutes |
| --- | --- | --- |
| 1 | Up to N attempts | 0–5 |
| 2 | Exponential backoff with jitter | 5–10 |
| 3 | An overall deadline; only retry retryable errors | 10–16 |
| Extra | Cancellation from another thread | spare time |

Build and run: `clang++ -std=c++23 -pthread starter.cpp && ./a.out`. No output means every `assert` passed.

---

## Step 1 — Up to N attempts (0–5 min)

**Send:**

> A call to another service sometimes fails because it's busy. Write a function that retries it. Make the test in `main()` pass, and add tests as you go.

**Starter file** (send with the prompt):

```cpp
#include <cassert>
#include <expected>
#include <functional>
#include <string>

struct Error {
  bool retryable;
  std::string msg;
};
using Result = std::expected<int, Error>;  // a value, or an error

// TODO: write Retry(op, attempts): call op until it succeeds, at most `attempts` times,
// and return the last result.

int main() {
  // TEST 1: up to N attempts
  {
    int calls = 0;
    auto flaky = [&]() -> Result {
      if (++calls < 3) {
        return std::unexpected(Error{true, "busy"});
      }
      return 42;
    };
    assert(Retry(flaky, 5) == 42 && calls == 3 &&
           "Retry() should return the value after two retryable failures");
    calls = 0;
    assert(!Retry(flaky, 2) && calls == 2 && "Retry() should give up after max attempts");
  }
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. *If the last attempt fails too, what should the caller get back?*
2. A `std::expected` is false when it holds an error: keep calling while it's false and attempts remain.
3. Call once before the loop, retry from attempt 1, and return whatever the last call gave.

**Watch for**
- Returning a bare `false` instead of the last error.
  ```cpp
  for (int i = 0; i < attempts; ++i) {
    if (Result r = op()) {
      return r;
    }
  }
  return false;  // ✗ becomes value 0: a fake success
  ```

**Ask**
- **If every attempt fails, what should it return?**<br>The last error, so the caller sees why it failed. Returning a bare `false` loses that.
- **1,000 clients each retry instantly against an overloaded service. What happens?**<br>They hammer it harder (a retry storm), so wait between attempts.

</details>

---

## Step 2 — Backoff with jitter (5–10 min)

**Send:**

> The service is overloaded and 1,000 clients each retry instantly. Wait between attempts: exponential backoff with a cap and jitter. Pass the sleep in so tests record the delays instead of waiting.

Expected shape:

```cpp
using ms = std::chrono::milliseconds;
struct Backoff {
  ms base{100}, cap{10'000};
  ms delay(int attempt, std::mt19937& rng) const;  // attempt 0, 1, 2, ...
};
Result Retry(const std::function<Result()>& op, int attempts, const Backoff& b, std::mt19937& rng,
             const std::function<void(ms)>& sleep);
```

Test to add (write the new `Retry` as an overload, so the step 1 test still runs):

```cpp
#include <algorithm>
#include <chrono>
#include <random>
#include <vector>

// TEST 2: backoff with jitter
{
  // delays grow and stay within [0, base * 2^k], capped
  std::mt19937 rng(1);
  std::vector<ms> slept;
  int calls = 0;
  auto always_busy = [&]() -> Result {
    ++calls;
    return std::unexpected(Error{true, "busy"});
  };
  Backoff b{ms(100), ms(1000)};
  assert(!Retry(always_busy, 6, b, rng, [&](ms d) { slept.push_back(d); }) &&
         "Retry() should fail when every attempt is busy");
  assert(calls == 6 && slept.size() == 5 &&
         "Retry() should try 6 times and sleep only between attempts");
  for (size_t k = 0; k < slept.size(); ++k) {
    assert(slept[k] >= ms(0) && slept[k] <= std::min(ms(100 << k), ms(1000)) &&
           "Retry() should keep each delay within [0, min(base * 2^k, cap)]");
  }
}
// END TEST 2
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. *If 1,000 clients all wait exactly the same time, when do they retry?*
2. Double the wait each attempt up to a cap, then pick a random wait between 0 and that.
3. `min(cap, base << attempt)`, then a `uniform_int_distribution` over `[0, that]`; call the passed-in `sleep` before each retry.

**Watch for**
- No cap, so the delay grows to hours or the shift overflows.
  ```cpp
  long long exp = b.base.count() << attempt;  // ✗ no min(cap, ...): overflows eventually
  ```
- No jitter, so clients that failed together retry together.
  ```cpp
  return std::min(cap, ms(base.count() << attempt));  // ✗ every client waits the same
  ```
- Calling `std::this_thread::sleep_for` directly, so the tests take minutes.
  ```cpp
  std::this_thread::sleep_for(b.delay(i - 1, rng));  // ✗ ignores the passed-in sleep
  ```

**Ask**
- **Why the randomness?**<br>Clients that failed at the same moment would otherwise retry at the same moments too, in synchronised waves. Jitter spreads them out. "Full jitter" (uniform between 0 and the backoff) spreads load best.
- **How do you test this without waiting?**<br>Pass the sleep function (and the clock, and the random generator) in; tests record what it would have slept.

</details>

---

## Step 3 — A deadline, and errors not worth retrying (10–16 min)

**Send:**

> Give up after an overall deadline, and don't retry errors that can't succeed.

Expected shape: `Result Retry(op, const Backoff& b, std::mt19937& rng, sleep, const std::function<ms()>& now, ms deadline)`. No attempt count.

Tests to add (another overload of `Retry`, so the earlier tests still run):

```cpp
// TEST 3: deadline, and errors not worth retrying
{
  std::mt19937 rng(1);
  int calls = 0;
  auto always_busy = [&]() -> Result {
    ++calls;
    return std::unexpected(Error{true, "busy"});
  };
  Backoff b{ms(100), ms(1000)};
  ms fake_now{0};
  auto now = [&] { return fake_now; };
  auto sleep = [&](ms d) { fake_now += d; };
  assert(!Retry(always_busy, b, rng, sleep, now, ms(3000)) &&
         "Retry() should fail once the deadline is reached");
  assert(fake_now < ms(3000) && calls >= 2 &&
         "Retry() should stop before the deadline after retrying");
  calls = 0;
  auto permanent = [&]() -> Result {
    ++calls;
    return std::unexpected(Error{false, "bad request"});
  };
  assert(!Retry(permanent, b, rng, sleep, now, ms(1'000'000)) && calls == 1 &&
         "Retry() should not retry a permanent error");
}
// END TEST 3
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. *Which failures could succeed if you tried again, and which never will?*
2. Check `retryable` before waiting, and check the clock before sleeping rather than after.
3. Return at once on success or a permanent error; return if `now() + wait >= deadline`.

**Watch for**
- Retrying everything forever, including errors that will fail the same way.
  ```cpp
  Result r = op();
  if (r) {
    return r;  // ✗ never checks r.error().retryable
  }
  ```
- Sleeping first and checking the deadline afterwards, so the last wait lands past it.
  ```cpp
  sleep(wait);
  if (now() >= deadline) {
    return r;  // ✗ checked after the wait overran
  }
  ```
- Never asking whether the operation is safe to repeat.

**Ask**
- **Which errors should you retry?**<br>Ones that might succeed later: timeouts, "busy" or "unavailable", a dropped connection. Not ones that will fail the same way: bad input, permission denied, not found. Retrying those just wastes time and load.
- **Is it safe to retry a request that timed out?**<br>Only if it's idempotent: the first attempt may have succeeded and only the reply was lost. Retrying "debit £100" could debit twice; fix it with an idempotency key the server deduplicates on.
- **Why a deadline as well as an attempt limit?**<br>The caller cares about total time, not attempt counts; backoff makes later attempts slower. Many systems pass the deadline down to the service so it can give up too.

</details>

---

## Extra — Cancellation from another thread

Cancellation from another thread (in the solution). Expected shape: `Result RetryCancellable(op, const Backoff& b, std::mt19937& rng, std::stop_token st)`. Test: request a stop during a 5-second backoff and check it returns at once.

```cpp
#include <stop_token>
#include <thread>

// TEST EXTRA: cancellation from another thread
{
  std::mt19937 rng(1);
  auto busy = []() -> Result { return std::unexpected(Error{true, "busy"}); };
  Backoff slow{ms(5000), ms(5000)};
  Result res = 0;
  auto start = std::chrono::steady_clock::now();
  {
    std::jthread t([&](std::stop_token st) { res = RetryCancellable(busy, slow, rng, st); });
    std::this_thread::sleep_for(ms(50));  // let it reach the 5 s backoff
    t.request_stop();
  }  // all joined
  assert(!res && res.error().msg == "cancelled" &&
         "RetryCancellable() should return a cancelled error on stop");
  assert(std::chrono::steady_clock::now() - start < ms(1000) &&
         "RetryCancellable() should wake at once on stop, not after 5 s");
}
// END TEST EXTRA
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. *While the thread sleeps through a 5-second backoff, how could anyone wake it?*
2. A plain sleep can't be interrupted; a condition-variable wait can.
3. `condition_variable_any::wait_for(lk, st, wait, pred)` returns early on stop; then return a "cancelled" error.

**Watch for**
- A plain `sleep_for` that blocks shutdown for seconds.
  ```cpp
  std::this_thread::sleep_for(b.delay(attempt, rng));  // ✗ a stop can't wake this
  if (st.stop_requested()) {
    return std::unexpected(Error{false, "cancelled"});
  }
  ```

</details>

---

## Solution

[`solution.cpp`](solution.cpp): one function per step (`RetryA`, `RetryB`, `RetryC`) plus the extra, all tested in its `main()`.

- **Step 1:** call once, retry while it fails, return the last result.
- **Step 2:** full jitter: a uniform delay in `[0, min(cap, base << attempt)]` before each retry.
- **Step 3:** stop on success or a permanent error, or before a wait that would cross the deadline.
- **Extra:** wait on a `condition_variable_any` with a `std::stop_token`, so a stop wakes it at once.

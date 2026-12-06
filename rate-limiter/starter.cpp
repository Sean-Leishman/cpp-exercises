// Rate limiter: starter file. Code on top, tests in main() below.
#include <cassert>
#include <cstdint>

using Time = int64_t;  // milliseconds; tests pass "now" explicitly

// Allow bursts of up to `burst` requests, refilling at `rate_per_sec` requests per second.
class RateLimiter {
 public:
  RateLimiter(double rate_per_sec, double burst) { (void)rate_per_sec; (void)burst; }
  bool allow(Time now) { (void)now; return true; }  // TODO
};

int main() {
  RateLimiter r(10, 3);  // 10 per second, bursts of 3
  assert(r.allow(0) && r.allow(0) && r.allow(0));
  assert(!r.allow(0));    // burst used up
  assert(!r.allow(50));   // only half a request has refilled
  assert(r.allow(100));   // one request refilled after 100 ms
}

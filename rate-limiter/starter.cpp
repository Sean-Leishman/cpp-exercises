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
  assert(r.allow(0) && r.allow(0) && r.allow(0) && "allow() should permit a burst of 3 requests at once");
  assert(!r.allow(0) && "allow() should refuse once the burst is used up");
  assert(!r.allow(50) && "allow() should refuse while only half a request has refilled");
  assert(r.allow(100) && "allow() should permit again once a request refills after 100 ms");
}

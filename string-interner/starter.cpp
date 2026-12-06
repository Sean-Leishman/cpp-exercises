// String interner: starter file. Code on top, tests in main() below.
#include <cassert>
#include <cstdint>
#include <string>
#include <string_view>

using Id = uint32_t;

// Gives each distinct string a small number. The same string always gets the same
// number, and the number can be turned back into the string.
class Interner {
 public:
  Id intern(std::string_view s) { (void)s; return 0; }    // TODO
  std::string_view name(Id id) const { (void)id; return {}; }  // TODO
};

int main() {
  Interner in;
  auto a = in.intern("AAPL"), m = in.intern("MSFT");
  assert(a != m && in.intern("AAPL") == a && "intern() should give distinct ids and the same id for a repeat");
  for (int i = 0; i < 1000; ++i) in.intern("S" + std::to_string(i));
  assert(in.name(a) == "AAPL" && in.name(m) == "MSFT" && "name() should still return the original strings after growth");
}

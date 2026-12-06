// String interner. Write your code above main(); the tests are in main() below.
#include <cassert>
#include <cstdint>
#include <string>
#include <string_view>

// TODO: write a class Interner.
// intern(s) gives each distinct string a small number; the same string always gets the same
// number. name(id) turns the number back into the string.

int main() {
  // TEST 1: intern and name
  {
    Interner in;
    auto a = in.intern("AAPL"), m = in.intern("MSFT");
    assert(a != m && in.intern("AAPL") == a &&
           "intern() should give distinct ids and the same id for a repeat");
    for (int i = 0; i < 1000; ++i) {
      in.intern("S" + std::to_string(i));
    }
    assert(in.name(a) == "AAPL" && in.name(m) == "MSFT" &&
           "name() should still return the original strings after growth");
  }
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}

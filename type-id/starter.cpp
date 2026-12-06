// TypeId<T>(): a number per type. Write your code above main(); the tests are in main() below.
#include <cassert>
#include <cstddef>

// TODO: write a function template TypeId<T>() that returns a std::size_t.
// The first type asked for gets 0, the next new type gets 1, and so on; the same type always
// gets the same number. No RTTI (no typeid).

int main() {
  // TEST 1: a number per type
  {
    struct Price {};
    struct Volume {};
    std::size_t price = TypeId<Price>();
    std::size_t volume = TypeId<Volume>();
    assert(price == 0 && volume == 1 &&
           "TypeId<T>() should number types 0, 1, 2... in order of first use");
    assert(TypeId<Price>() == price && TypeId<Volume>() == volume &&
           "TypeId<T>() should return the same number for the same type every time");
    assert(TypeId<int>() == 2 && TypeId<const int>() == 3 &&
           "int and const int are different types and should get different numbers");
  }
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}

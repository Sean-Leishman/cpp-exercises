// Join two inputs. Write your code above main(); the tests are in main() below.
#include <cassert>
#include <string>
#include <vector>

struct Row {
  int key;
  std::string val;
};
struct Joined {
  int key;
  std::string left, right;
  bool operator==(const Joined&) const = default;
};

// TODO: write Join(left, right). Both inputs are sorted by key.
// Return one Joined for every pair of rows with equal keys.

int main() {
  // TEST 1: sorted inputs, unique keys
  {
    std::vector<Row> trades = {{1, "t1"}, {2, "t2"}, {4, "t4"}};
    std::vector<Row> quotes = {{2, "q2"}, {3, "q3"}, {4, "q4"}, {5, "q5"}};
    assert((Join(trades, quotes) == std::vector<Joined>{{2, "t2", "q2"}, {4, "t4", "q4"}}) &&
           "Join() should return one row per key found in both inputs");
    assert(Join({}, quotes).empty() && "Join() should return nothing when one input is empty");
  }
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}

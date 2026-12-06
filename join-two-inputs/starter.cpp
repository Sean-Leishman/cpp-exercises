// Join two inputs: starter file. Code on top, tests in main() below.
#include <cassert>
#include <string>
#include <vector>

struct Row { int key; std::string val; };
struct Joined {
  int key;
  std::string left, right;
  bool operator==(const Joined&) const = default;
};

// Both inputs are sorted by key. Return one Joined for every pair of rows with equal keys.
std::vector<Joined> Join(const std::vector<Row>& left, const std::vector<Row>& right) {
  (void)left; (void)right;
  return {};  // TODO
}

int main() {
  std::vector<Row> trades = {{1, "t1"}, {2, "t2"}, {4, "t4"}};
  std::vector<Row> quotes = {{2, "q2"}, {3, "q3"}, {4, "q4"}, {5, "q5"}};
  assert((Join(trades, quotes) == std::vector<Joined>{{2, "t2", "q2"}, {4, "t4", "q4"}}) && "Join() should return one row per key found in both inputs");
}

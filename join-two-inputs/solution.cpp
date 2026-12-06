// Join two inputs on a key, one function per stage.
#include <algorithm>
#include <cassert>
#include <optional>
#include <tuple>
#include <string>
#include <unordered_map>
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

// ---- Stage A: merge join, both inputs sorted by key, keys unique --------------
std::vector<Joined> MergeJoinUnique(const std::vector<Row>& l, const std::vector<Row>& r) {
  std::vector<Joined> out;
  size_t i = 0, j = 0;
  while (i < l.size() && j < r.size()) {
    if (l[i].key < r[j].key) {
      ++i;
    } else if (r[j].key < l[i].key) {
      ++j;
    } else {
      out.push_back({l[i].key, l[i].val, r[j].val});
      ++i;
      ++j;
    }
  }
  return out;
}

// ---- Stage B: duplicate keys on both sides -> every pair in the two runs -------
std::vector<Joined> MergeJoin(const std::vector<Row>& l, const std::vector<Row>& r) {
  std::vector<Joined> out;
  size_t i = 0, j = 0;
  while (i < l.size() && j < r.size()) {
    if (l[i].key < r[j].key) {
      ++i;
      continue;
    }
    if (r[j].key < l[i].key) {
      ++j;
      continue;
    }
    int k = l[i].key;
    size_t i_end = i, j_end = j;  // find the end of each run of equal keys
    while (i_end < l.size() && l[i_end].key == k) {
      ++i_end;
    }
    while (j_end < r.size() && r[j_end].key == k) {
      ++j_end;
    }
    for (size_t a = i; a < i_end; ++a) {
      for (size_t b = j; b < j_end; ++b) {
        out.push_back({k, l[a].val, r[b].val});
      }
    }
    i = i_end;
    j = j_end;
  }
  return out;
}

// ---- Stage C: hash join, inputs in any order ------------------------------------
// Build a table on the smaller input, then stream the larger one past it.
std::vector<Joined> HashJoin(const std::vector<Row>& l, const std::vector<Row>& r) {
  bool build_left = l.size() <= r.size();
  const auto& build = build_left ? l : r;
  const auto& probe = build_left ? r : l;
  std::unordered_map<int, std::vector<const std::string*>> table;
  table.reserve(build.size());
  for (const auto& row : build) {
    table[row.key].push_back(&row.val);
  }
  std::vector<Joined> out;
  for (const auto& row : probe) {
    auto it = table.find(row.key);
    if (it == table.end()) {
      continue;
    }
    for (const std::string* v : it->second) {
      out.push_back(build_left ? Joined{row.key, *v, row.val} : Joined{row.key, row.val, *v});
    }
  }
  return out;
}

// ---- Extension: left outer join (keep unmatched left rows) ----------------------
struct LeftJoined {
  int key;
  std::string left;
  std::optional<std::string> right;
};
std::vector<LeftJoined> LeftMergeJoin(const std::vector<Row>& l, const std::vector<Row>& r) {
  std::vector<LeftJoined> out;
  size_t j = 0;
  for (size_t i = 0; i < l.size();) {
    int k = l[i].key;
    while (j < r.size() && r[j].key < k) {
      ++j;
    }
    size_t i_end = i, j_end = j;
    while (i_end < l.size() && l[i_end].key == k) {
      ++i_end;
    }
    while (j_end < r.size() && r[j_end].key == k) {
      ++j_end;
    }
    for (size_t a = i; a < i_end; ++a) {
      if (j == j_end) {
        out.push_back({k, l[a].val, std::nullopt});  // no match: keep it, right is empty
      }
      for (size_t b = j; b < j_end; ++b) {
        out.push_back({k, l[a].val, r[b].val});
      }
    }
    i = i_end;
  }
  return out;
}

int main() {
  {
    auto Join = MergeJoinUnique;  // your Join
    // TEST 1: sorted inputs, unique keys
    {
      std::vector<Row> trades = {{1, "t1"}, {2, "t2"}, {4, "t4"}};
      std::vector<Row> quotes = {{2, "q2"}, {3, "q3"}, {4, "q4"}, {5, "q5"}};
      assert((Join(trades, quotes) == std::vector<Joined>{{2, "t2", "q2"}, {4, "t4", "q4"}}) &&
             "Join() should return one row per key found in both inputs");
      assert(Join({}, quotes).empty() && "Join() should return nothing when one input is empty");
    }
    // END TEST 1
  }
  {
    auto Join = MergeJoin;  // your Join
    // TEST 2: duplicate keys
    {
      std::vector<Row> l = {{1, "a"}, {2, "b"}, {2, "c"}, {3, "d"}};
      std::vector<Row> r = {{2, "x"}, {2, "y"}, {2, "z"}, {3, "w"}, {9, "q"}};
      auto mj = Join(l, r);
      // two 2s x three 2s, plus the 3
      assert(mj.size() == 2 * 3 + 1 && "Join() should emit every pair of rows with equal keys");
      assert(mj.back() == (Joined{3, "d", "w"}) &&
             "Join() should end with the pair for the last key");
    }
    // END TEST 2
  }
  {
    auto Join = MergeJoin;  // your Join (step 2); HashJoin is new
    // TEST 3: unsorted inputs, hash join
    {
      auto Sorted = [](std::vector<Joined> v) {
        std::sort(v.begin(), v.end(), [](const Joined& a, const Joined& b) {
          return std::tie(a.key, a.left, a.right) < std::tie(b.key, b.left, b.right);
        });
        return v;
      };
      std::vector<Row> l = {{1, "a"}, {2, "b"}, {2, "c"}, {3, "d"}};
      std::vector<Row> r = {{2, "x"}, {2, "y"}, {2, "z"}, {3, "w"}, {9, "q"}};
      auto mj = Join(l, r);
      std::vector<Row> ls = {{3, "d"}, {2, "c"}, {1, "a"}, {2, "b"}};  // unsorted
      std::vector<Row> rs = {{9, "q"}, {2, "z"}, {3, "w"}, {2, "x"}, {2, "y"}};
      assert(Sorted(HashJoin(ls, rs)) == Sorted(mj) &&
             "HashJoin() should match the merge join result on unsorted inputs");
      // build side chosen by size
      assert(Sorted(HashJoin(rs, ls)).size() == mj.size() &&
             "HashJoin() should give the same row count with inputs swapped");
    }
    // END TEST 3
  }
  // TEST EXTRA: left outer join
  {
    std::vector<Row> l = {{1, "a"}, {2, "b"}, {2, "c"}, {3, "d"}};
    std::vector<Row> r = {{2, "x"}, {2, "y"}, {2, "z"}, {3, "w"}, {9, "q"}};
    auto lj = LeftMergeJoin(l, r);
    assert(lj.size() == 1 + 6 + 1 && lj[0].key == 1 && !lj[0].right &&
           "LeftMergeJoin() should keep unmatched left rows with no right value");
  }
  // END TEST EXTRA
  return 0;
}

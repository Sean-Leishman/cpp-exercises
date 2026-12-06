# Join Two Inputs

Algorithms: merge join, duplicate keys, hash join. How databases actually join. About 15–20 minutes.

| Step | Ask for | Minutes |
| --- | --- | --- |
| 1 | Sorted inputs, unique keys | 0–6 |
| 2 | Keys repeat on both sides | 6–12 |
| 3 | Unsorted inputs: hash join | 12–18 |
| Extra | Left outer join; which algorithm when | spare time |

---

## 1. Send this

> Two lists of rows, each with a key and a value, both sorted by key. Return every pair of rows with equal keys, like a SQL join. Make the test in `main()` pass, and add tests as you go.

Build and run: `clang++ -std=c++20 -pthread starter.cpp && ./a.out`. No output means every `assert` passed.

```cpp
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

// ---- Tests ----
int main() {
  std::vector<Row> trades = {{1, "t1"}, {2, "t2"}, {4, "t4"}};
  std::vector<Row> quotes = {{2, "q2"}, {3, "q3"}, {4, "q4"}, {5, "q5"}};
  assert((Join(trades, quotes) == std::vector<Joined>{{2, "t2", "q2"}, {4, "t4", "q4"}}));
}
```

---

## 2. Then send these, one at a time

### Step 2: duplicate keys

> Keys can repeat in both inputs. A join returns every combination.

Test to add (the solution calls this `MergeJoin`; here it is `Join`):

```cpp
std::vector<Row> l = {{1, "a"}, {2, "b"}, {2, "c"}, {3, "d"}};
std::vector<Row> r = {{2, "x"}, {2, "y"}, {2, "z"}, {3, "w"}, {9, "q"}};
auto mj = Join(l, r);
assert(mj.size() == 2 * 3 + 1);  // two 2s x three 2s, plus the 3
assert(mj.back() == (Joined{3, "d", "w"}));
```

### Step 3: unsorted inputs

> Now the inputs arrive in any order.

Expected shape: a new function `std::vector<Joined> HashJoin(const std::vector<Row>& l, const std::vector<Row>& r)`. Output order doesn't matter, so the test sorts before comparing.

Tests to add (after the step 2 test; they reuse `mj`):

```cpp
#include <algorithm>
#include <tuple>

static std::vector<Joined> Sorted(std::vector<Joined> v) {
  std::sort(v.begin(), v.end(), [](const Joined& a, const Joined& b) {
    return std::tie(a.key, a.left, a.right) < std::tie(b.key, b.left, b.right);
  });
  return v;
}

std::vector<Row> ls = {{3, "d"}, {2, "c"}, {1, "a"}, {2, "b"}};  // unsorted
std::vector<Row> rs = {{9, "q"}, {2, "z"}, {3, "w"}, {2, "x"}, {2, "y"}};
assert(Sorted(HashJoin(ls, rs)) == Sorted(mj));
assert(Sorted(HashJoin(rs, ls)).size() == mj.size());  // build side chosen by size
```

---

## 3. Solution

[`solution.cpp`](solution.cpp): one function per step (`MergeJoinUnique`, `MergeJoin`, `HashJoin`) plus the extra, all tested in its `main()`.

- **Step 1:** two pointers; advance whichever side has the smaller key, emit and advance both on equal keys. O(n + m), constant memory beyond the output.
- **Step 2:** on equal keys, find the end of the run of that key on each side, emit every pair from the two runs, then jump both pointers to the run ends.
- **Step 3:** build an `unordered_map<int, vector<const string*>>` on the smaller input, then stream the larger one past it, keeping `left`/`right` the right way round whichever side was built.
- **Extra:** `LeftMergeJoin` returns `std::optional<std::string>` for the right side and emits the left row with `nullopt` when its run on the right is empty.

Other designs that are fine: for step 1, a nested loop (O(n×m): correct, then ask "both are sorted: can you do better?") or binary-searching each left key in the right input (O(n log m), good when one side is tiny); for step 3, sort both inputs then merge join (O(n log n), but the output comes out sorted and memory can stay small using an external sort), or `std::unordered_multimap` for the table.

---

## 4. What you may run into

**Common mistakes**
- Not moving past the nested loop when told the inputs are sorted.
- Advancing both pointers after one match: outputs one pair per run of duplicates instead of every pair.
- Advancing only one side and rescanning without resetting the other.
- An off-by-one at the end of a run.

**Questions and answers**
- *What does the merge join cost?* O(n + m): each step moves one pointer forward and neither ever goes back. Memory beyond the output is constant.
- *Two runs of 10,000 equal keys each. How big is the output?* 100 million rows: a join's output can be much bigger than its inputs. That's why databases estimate join sizes before choosing a plan.
- *How would you return results without holding them all in memory?* An iterator or a callback per row, streaming them out.
- *Hash join or sort then merge: how do you choose?* Hash join is O(n + m) and needs the smaller side in memory. Sort-merge costs O(n log n) to sort but needs little memory, produces sorted output, and is free if the inputs are already sorted (an index, or files sorted by key). If neither fits in memory, both have disk-based versions (grace hash join, external sort).
- *Why build the table on the smaller side?* Memory is proportional to the build side, and probing is a streaming pass over the bigger one.

**Extras, if there's time**
- Left outer join: keep left rows that have no match, with an empty right value (in the solution). Test:

  ```cpp
  auto lj = LeftMergeJoin(l, r);
  assert(lj.size() == 1 + 6 + 1 && lj[0].key == 1 && !lj[0].right);
  ```
- *Which join does SQL use for a query with WHERE on an indexed column?* Often a nested-loop join using the index: for each row on one side, an index lookup on the other.

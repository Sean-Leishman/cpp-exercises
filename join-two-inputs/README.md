# Join Two Inputs

Algorithms: merge join, duplicate keys, hash join. How databases actually join. About 15–20 minutes.

| Step | Ask for | Minutes |
| --- | --- | --- |
| 1 | Sorted inputs, unique keys | 0–6 |
| 2 | Keys repeat on both sides | 6–12 |
| 3 | Unsorted inputs: hash join | 12–18 |
| Extra | Left outer join; which algorithm when | spare time |

Build and run: `clang++ -std=c++20 -pthread starter.cpp && ./a.out`. No output means every `assert` passed.

---

## Step 1 — Sorted inputs, unique keys (0–6 min)

**Send:**

> Two lists of rows, each with a key and a value, both sorted by key. Return every pair of rows with equal keys, like a SQL join. Make the test in `main()` pass, and add tests as you go.

**Starter file** (send with the prompt):

```cpp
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
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. Both inputs are sorted: if the left key is smaller than the right key, can that left row match anything further right?
2. Two indices, one per input, that only ever move forward.
3. Advance whichever side has the smaller key; on equal keys emit and advance both.

**Watch for**
- Not moving past the nested loop when told the inputs are sorted.
  ```cpp
  for (const Row& a : left) {
    for (const Row& b : right) {  // ✗ O(n×m): ignores that both are sorted
      if (a.key == b.key) {
        out.push_back({a.key, a.val, b.val});
      }
    }
  }
  ```

**Other solutions that are fine**
- Nested loop: O(n×m), correct; then ask "both are sorted: can you do better?"
- Binary-search each left key in the right input: O(n log m), good when one side is tiny.

**Ask**
- **What does the merge join cost?**<br>O(n + m): each step moves one pointer forward and neither ever goes back. Memory beyond the output is constant.
- **A key appears twice on the left and three times on the right. What does your code output?**<br>Leads straight into step 2.

</details>

---

## Step 2 — Duplicate keys (6–12 min)

**Send:**

> Keys can repeat in both inputs. A join returns every combination.

Test to add:

```cpp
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
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. Key 2 appears twice on the left and three times on the right: how many rows should come out, and how many does your loop emit?
2. On equal keys, work with the whole run of that key on each side, not single rows.
3. Find where each run ends, emit every pair from the two runs, then jump both indices to the run ends.

**Watch for**
- Advancing both pointers after one match: one pair per run of duplicates instead of every pair.
  ```cpp
  else {
    out.push_back({l[i].key, l[i].val, r[j].val});
    ++i;
    ++j;
  }  // ✗ pairs rows 1:1, not every combination
  ```
- Advancing only one side and rescanning without resetting the other.
  ```cpp
  while (j < r.size() && r[j].key == l[i].key) {
    out.push_back({l[i].key, l[i].val, r[j++].val});  // ✗ j not reset for the next duplicate
  }
  ++i;
  ```
- An off-by-one at the end of a run.
  ```cpp
  while (i_end + 1 < l.size() && l[i_end + 1].key == k) {
    ++i_end;  // i_end = last row of run
  }
  for (size_t a = i; a < i_end; ++a) {  // ✗ skips the run's last row
  }
  ```

**Ask**
- **Two runs of 10,000 equal keys each. How big is the output?**<br>100 million rows: a join's output can be much bigger than its inputs. That's why databases estimate join sizes before choosing a plan.
- **How would you return results without holding them all in memory?**<br>An iterator or a callback per row, streaming them out.

</details>

---

## Step 3 — Unsorted inputs (12–18 min)

**Send:**

> Now the inputs arrive in any order.

Expected shape: a new function `std::vector<Joined> HashJoin(const std::vector<Row>& l, const std::vector<Row>& r)`. Output order doesn't matter, so the test sorts before comparing.

Tests to add:

```cpp
#include <algorithm>
#include <tuple>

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
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. Without sorted order, how do you find the rows with a given key without scanning the whole other input?
2. Put one input in a hash table keyed by key, then stream the other past it.
3. Build an `unordered_map<int, vector<...>>` on the smaller input, probe with the larger, and keep `left`/`right` the right way round.

**Watch for**
- Choosing the build side by size but not swapping `left`/`right` back in the output.
  ```cpp
  for (const std::string* v : it->second) {
    out.push_back({row.key, *v, row.val});  // ✗ backwards when the table was built on r
  }
  ```

**Other solutions that are fine**
- Sort both inputs, then merge join: O(n log n), but output comes out sorted and memory can stay small with an external sort.
- `std::unordered_multimap` for the table: same idea, different container.

**Ask**
- **Hash join or sort then merge: how do you choose?**<br>Hash join is O(n + m) and needs the smaller side in memory. Sort-merge costs O(n log n) to sort but needs little memory, produces sorted output, and is free if the inputs are already sorted (an index, or files sorted by key). If neither fits in memory, both have disk-based versions (grace hash join, external sort).
- **Why build the table on the smaller side?**<br>Memory is proportional to the build side, and probing is a streaming pass over the bigger one.

</details>

---

## Extra — Left outer join

**Send:**

> Keep left rows that have no match, with an empty right value.

Test to add:

```cpp
// TEST EXTRA: left outer join
{
  std::vector<Row> l = {{1, "a"}, {2, "b"}, {2, "c"}, {3, "d"}};
  std::vector<Row> r = {{2, "x"}, {2, "y"}, {2, "z"}, {3, "w"}, {9, "q"}};
  auto lj = LeftMergeJoin(l, r);
  assert(lj.size() == 1 + 6 + 1 && lj[0].key == 1 && !lj[0].right &&
         "LeftMergeJoin() should keep unmatched left rows with no right value");
}
// END TEST EXTRA
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. What should the output row hold for a left row that matches nothing?
2. The right value becomes optional.
3. In the step 2 merge, when a left key has no run on the right, emit each of its rows with `nullopt`.

**Watch for**
- Skipping left rows whose run on the right is empty: that's the inner join again.
  ```cpp
  if (j == j_end) {
    i = i_end;
    continue;
  }  // ✗ unmatched left rows vanish
  ```

**Ask**
- **Which join does SQL use for a query with WHERE on an indexed column?**<br>Often a nested-loop join using the index: for each row on one side, an index lookup on the other.

</details>

---

## Solution

[`solution.cpp`](solution.cpp): one function per step (`MergeJoinUnique`, `MergeJoin`, `HashJoin`) plus the extra, all tested in its `main()`.

- **Step 1:** two pointers; advance the smaller key, emit and advance both on equal keys.
- **Step 2:** on equal keys, emit every pair from the two runs, then jump to the run ends.
- **Step 3:** hash table on the smaller input, stream the larger past it.
- **Extra:** `LeftMergeJoin` emits unmatched left rows with a `nullopt` right side.

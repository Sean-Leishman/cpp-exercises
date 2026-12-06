# String Interner

Memory and lifetimes: one copy of each string, views that must not dangle. About 15 minutes.

| Step | Ask for | Minutes |
| --- | --- | --- |
| 1 | `intern` and `name` | 0–5 |
| 2 | Don't store each string twice or allocate on every lookup | 5–10 |
| 3 | Pack the characters into a few big blocks instead of one allocation per name | 10–15 |
| Extra | Many threads, mostly lookups; a `Symbol` type | spare time |

Build and run: `clang++ -std=c++20 -pthread starter.cpp && ./a.out`. No output means every `assert` passed.

---

## Step 1 — `intern` and `name` (0–5 min)

**Send:**

> We receive millions of messages that each carry a ticker like "AAPL". Comparing, hashing and storing those strings over and over is slow and wastes memory. Write a class that gives each distinct string a small number the first time it's seen, returns the same number every time after that, and can turn the number back into the string. Make the test in `main()` pass, and add tests as you go.

If asked what that's called: interning. Python's `sys.intern` and a compiler's table of identifiers work this way.

**Starter file** (send with the prompt):

```cpp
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
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. *Given an id, where would you find its string again?*
2. One map from string to id, and a vector indexed by id for the way back.
3. `try_emplace` the string into an `unordered_map<std::string, Id>` with the vector's size as the id; on insert, push it onto the vector.

**Watch for**
- `name()` returning a `string_view` into a temporary.
  ```cpp
  std::string_view name(Id id) const {
    std::string s = names_.at(id);
    return s;  // ✗ view of a local, dead on return
  }
  ```
- Narrowing `size()` to `Id` without an explicit cast.
  ```cpp
  Id id = names_.size();  // ✗ size_t silently narrowed to uint32_t
  ```

**Ask**
- **Why `uint32_t` and not `size_t` for the id?**<br>Either is fine; what matters is the reason. `size_t` matches what containers return, so no cast. `uint32_t` allows about 4 billion symbols and halves the id's size, which matters wherever ids are stored in bulk: `{int64 ts; double price; id; uint32 qty}` is 24 bytes with a `uint32_t` id and 32 with a `size_t` one. With `uint32_t`, cast from `size()` explicitly, ideally with a check that the count stays below the limit.

</details>

---

## Step 2 — No second copy, no allocation on a hit (5–10 min)

**Send:**

> What does each call to `intern` cost, even when the string is already known? Store each string once, and don't allocate when looking up a string you've seen before.

A common first attempt keys the map by views into a `std::vector<std::string>`. If that's what comes back, show it and ask: *"This passes a test with long names. Is it correct?"* The test below fails against it in a normal build: lookups read the dangling views.

Test to add (more strings, so the storage grows, and a lookup from a `std::string`):

```cpp
#include <vector>

// TEST 2: no second copy, no allocation on a hit
{
  Interner in;
  auto a = in.intern("apple"), b = in.intern("banana");
  std::string s = "apple";
  assert(in.intern(s) == a && a != b &&
         "intern() should give distinct ids and the same id for a repeat");
  std::vector<decltype(a)> ids;
  for (int i = 0; i < 5000; ++i) {
    ids.push_back(in.intern("k" + std::to_string(i)));  // force growth
  }
  for (int i = 0; i < 5000; ++i) {
    assert(in.intern("k" + std::to_string(i)) == ids[i] &&
           "intern() should find every string again after growth");
  }
  assert(in.name(a) == "apple" && in.name(b) == "banana" && in.intern("k4") == in.intern("k4") &&
         "name() and intern() should stay stable after growth");
}
// END TEST 2
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. *When a `std::vector<std::string>` grows, where do a short string's characters go?*
2. Keep each string in storage whose elements never move, and key the map by views into it.
3. Storage that never moves: a `std::deque<std::string>`, a `std::vector<std::unique_ptr<std::string>>`, or the map's own keys. `find` with the `string_view` first; only on a miss store the string and insert a view of the stored copy.

**Watch for**
- Views into a `std::vector<std::string>`: growth moves short strings' characters (up to 15 in libstdc++), so the views dangle; the step 2 test fails in a normal build (ASan calls it heap-use-after-free).
  ```cpp
  names_.emplace_back(s);           // names_ is a std::vector<std::string>
  ids_.emplace(names_.back(), id);  // ✗ view dangles when names_ grows
  ```
- Building a `std::string` before the lookup, so every hit still allocates.
  ```cpp
  auto [it, inserted] = ids_.try_emplace(std::string(s), id);  // ✗ allocates even on a hit
  ```

**Other solutions that are fine**
- `std::vector<std::unique_ptr<std::string>>`: the strings themselves never move; one extra allocation per string.
- Let the map own the strings: `unordered_map<std::string, Id>` (with a transparent hash) plus `std::vector<const std::string*>` pointing at its keys for `name()`. Map nodes never move, even on rehash. One copy, no deque.
- `std::list<std::string>`: nodes never move; two pointers of overhead per string.
- `reserve()` up front: works only when the number of symbols is known in advance.
- `unordered_map<std::string, Id>` with a transparent hash: C++20 heterogeneous lookup by `string_view`, no allocation on a hit.

**Ask**
- **This passes a test with long names. Is it correct?**<br>No: vector growth moves the strings, and short strings carry their characters with them, so the views dangle.
- **Why do long names survive the vector growing?**<br>Moving a long string moves only its heap pointer, so the characters stay put. That difference is why the bug hides in tests.
- **How long is the `string_view` from `name()` valid?**<br>As long as the interner lives, because the storage (deque, owned pointers, map keys or arena) never moves or frees its strings. That promise belongs in the comment above `name()`.

</details>

---

## Step 3 — One arena of characters (10–15 min)

**Send:**

> A million symbols: what does each one cost in memory? Pack the characters into a few big blocks instead of one allocation per name. `name()` must stay valid for as long as the interner lives.

Test to add (one very large string, then enough small ones to fill several blocks):

```cpp
// TEST 3: one arena of characters
{
  Interner c;
  std::string big(40000, 'x');
  auto id = c.intern(big);
  for (int i = 0; i < 20000; ++i) {
    c.intern("w" + std::to_string(i));
  }
  assert(c.name(id) == big && c.intern(big) == id &&
         "name() should still return a large string after many interns");
}
// END TEST 3
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. *Once a view points into a block, what must never happen to that block?*
2. Copy each new string into the current block; when it's full start another, and never free or move the old ones.
3. 64 KB blocks; strings bigger than a quarter of a block get their own allocation; the map and `names_` hold `string_view`s into the blocks.

**Watch for**
- Growing a block by reallocating it, which moves every character the views point at.
  ```cpp
  size_t off = arena_.size();  // arena_ is one std::string
  arena_.append(s);            // ✗ may reallocate, moving every viewed char
  return std::string_view(arena_).substr(off, s.size());
  ```
- A very large string (the test uses 40,000 characters) with no path of its own: it overruns small blocks or wastes most of one.
  ```cpp
  if (used_ + s.size() > kBlock) {
    blocks_.push_back(std::make_unique<char[]>(kBlock));
    used_ = 0;
  }
  std::memcpy(blocks_.back().get() + used_, s.data(), s.size());  // ✗ overruns when s.size() > kBlock
  ```

**Ask**
- **A million symbols: what does each cost in memory?**<br>A string object (32 bytes), heap storage if longer than 15 characters, a hash node and a deque slot. Packing the characters into big blocks cuts that, but only matters at that scale.

</details>

---

## Extra — Many threads, mostly lookups

**Send:**

> Now many threads call `intern()` and `name()` at the same time, and almost every call is for a string that's already interned. Make it safe, and keep lookups fast.

If they reach for a lock straight away, follow up: *"Most calls are lookups. Do two lookups need to wait for each other?"*

Test to add:

```cpp
#include <thread>
#include <vector>

// TEST EXTRA: many threads, mostly lookups
{
  Interner in;
  std::vector<std::thread> ts;
  std::vector<std::vector<decltype(in.intern(""))>> got(4);
  for (int t = 0; t < 4; ++t) {
    ts.emplace_back([&, t] {
      for (int i = 0; i < 2000; ++i) {
        got[t].push_back(in.intern("s" + std::to_string(i % 500)));
      }
    });
  }
  for (auto& th : ts) {
    th.join();
  }
  for (int t = 1; t < 4; ++t) {
    assert(got[t] == got[0] && "intern() should give every thread the same ids");
  }
  assert(in.name(got[0][7]) == "s7" &&
         "name() should return the string interned under concurrency");
}
// END TEST EXTRA
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. *Almost every call is a hit: do two lookups need to wait for each other?*
2. A `std::shared_mutex`: shared mode for lookups, exclusive mode for inserts.
3. Look up under a `shared_lock`; on a miss release it, take a `unique_lock`, and look up again before inserting.

**Watch for**
- Inserting after the shared lock is released without checking again.
  ```cpp
  std::unique_lock lk(m_);
  const std::string& stored = names_.emplace_back(s);  // ✗ no second find: duplicate ids
  ```
- Locking in `name()`, which is `const`, without making the mutex `mutable`: it won't compile, and the "fix" is often worse.
  ```cpp
  std::string_view name(Id id) const {
    std::shared_lock lk(m_);  // ✗ m_ is const here: declare it `mutable std::shared_mutex m_;`
  ```
  ```cpp
  std::string_view name(Id id) {  // ✗ dropped const to make it compile
  ```

**Other solutions that are fine**
- A plain `std::mutex`: simpler and correct, and one lock covers find and insert, so no second lookup. Every lookup takes turns, though.
- A sharded set of plain mutexes: can beat a `shared_mutex` under heavy contention, whose counter is one cache line every reader writes; measure first.
- A read-mostly copy-on-write snapshot: can be faster for very short critical sections under heavy contention.

**Ask**
- **Why check twice?**<br>Between releasing the shared lock and taking the exclusive one, another thread may have interned the same string. Without the second check one string gets two ids.
- **Why not upgrade the shared lock in place?**<br>Two readers trying to upgrade would wait for each other forever, so release and re-take, and that gap is why the second check exists.
- **Is the `string_view` from `name()` still safe after unlocking?**<br>Yes: the stored strings never move.
- **`name()` is `const` but locks the mutex. How does that compile?**<br>The mutex is `mutable`. Locking changes the mutex, not the interner's observable state. And `const` methods are expected to be safe to call from many threads at once, which is exactly what the lock provides.
- **Why a `shared_mutex` and not a `std::mutex`?**<br>Almost every call is a lookup, and with a `shared_mutex` lookups run side by side. But each lock costs more (every reader updates one shared counter), so for very short lookups a plain mutex can be as fast. It's a choice to measure, not a default.

</details>

---

## Extra — A `Symbol` type

**Send:**

> Callers keep mixing up symbol ids with ordinary integers. Make that impossible.

Not in the solution file.

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. *What would stop someone writing `Symbol x = 3;`?*
2. A class wrapping the id, with no conversion to or from `int`, that only the table can create.
3. A private constructor with the table as `friend`, a defaulted `<=>`, a `std::hash` specialisation and `name()`.

**Watch for**
- A `Symbol` that outlives its table dangles.
  ```cpp
  Symbol sym = SymbolTable{}.intern("AAPL");  // ✗ table dies at the semicolon
  sym.name();
  ```
- Leaving the table pointer out of the comparison, so symbols from two tables can compare equal.
  ```cpp
  bool operator==(const Symbol& o) const {
    return id_ == o.id_;
  }  // ✗ ignores table_
  ```

**Other solutions that are fine**
- `enum class Symbol : uint32_t {}`: the simplest strong type, 4 bytes, but no `name()` of its own.
- A struct holding just the id, with explicit construction: no conversions, no table pointer.

**Ask**
- **Why make the constructor private?**<br>So the only way to get a `Symbol` is from a table, which guarantees every `Symbol` refers to a real string.
- **How big is your `Symbol`?**<br>16 bytes: the table pointer plus the id, padded. Without the pointer it's 4.

</details>

---

## Solution

[`solution.cpp`](solution.cpp): one class per step (`InternerA`, `InternerB`, `InternerC`) plus the extra (`InternerConcurrent`) and the broken version (`InternerBroken`), all tested in its `main()`. Run the broken one with `clang++ -std=c++20 solution.cpp && ./a.out trap`: it fails its first assert in a normal build. Add `-fsanitize=address` to see the use-after-free named.

- **Step 1:** `unordered_map<std::string, Id>` plus `vector<std::string>`; works, but allocates per lookup and stores every name twice.
- **Step 2:** each string stored once in a `std::deque`, which never moves it; the map is keyed by `string_view`s into it.
- **Step 3:** characters copied into 64 KB blocks that are never freed or moved.
- **Extra:** a `std::shared_mutex`, with a second lookup under the exclusive lock.

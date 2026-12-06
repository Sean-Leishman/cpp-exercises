# String Interner

Memory and lifetimes: one copy of each string, views that must not dangle. About 15 minutes.

| Step | Ask for | Minutes |
| --- | --- | --- |
| 1 | `intern` and `name` | 0–5 |
| 2 | Don't store each string twice or allocate on every lookup | 5–10 |
| 3 | Pack the characters into a few big blocks instead of one allocation per name | 10–15 |
| Extra | Many threads, mostly lookups; a `Symbol` type | spare time |

---

## 1. Send this

> We receive millions of messages that each carry a ticker like "AAPL". Comparing, hashing and storing those strings over and over is slow and wastes memory. Write a class that gives each distinct string a small number the first time it's seen, returns the same number every time after that, and can turn the number back into the string. Make the test in `main()` pass, and add tests as you go.

If asked what that's called: interning. Python's `sys.intern` and a compiler's table of identifiers work this way.

Build and run: `clang++ -std=c++20 -pthread starter.cpp && ./a.out`. No output means every `assert` passed.

```cpp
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

// ---- Tests ----
int main() {
  Interner in;
  Id a = in.intern("AAPL"), m = in.intern("MSFT");
  assert(a != m && in.intern("AAPL") == a);
  for (int i = 0; i < 1000; ++i) in.intern("S" + std::to_string(i));
  assert(in.name(a) == "AAPL" && in.name(m) == "MSFT");
}
```

---

## 2. Then send these, one at a time

### Step 2: no second copy, no allocation on a hit

> What does each call to `intern` cost, even when the string is already known? Store each string once, and don't allocate when looking up a string you've seen before.

A common first attempt keys the map by views into a `std::vector<std::string>`. If that's what comes back, show it and ask: *"This passes a test with long names. Is it correct?"* Build with `-fsanitize=address` to see it fail.

Test to add (more strings, so the storage grows, and a lookup from a `std::string`):

```cpp
{
  Interner in;
  Id a = in.intern("apple"), b = in.intern("banana");
  std::string s = "apple";
  assert(in.intern(s) == a && a != b);
  for (int i = 0; i < 5000; ++i) in.intern("k" + std::to_string(i));  // force growth
  assert(in.name(a) == "apple" && in.name(b) == "banana" && in.intern("k42") == in.intern("k42"));
}
```

### Step 3: one arena of characters

> A million symbols: what does each one cost in memory? Pack the characters into a few big blocks instead of one allocation per name. `name()` must stay valid for as long as the interner lives.

Test to add (a string bigger than a block, then enough small ones to fill several blocks):

```cpp
{
  Interner c;
  std::string big(40000, 'x');
  Id id = c.intern(big);
  for (int i = 0; i < 20000; ++i) c.intern("w" + std::to_string(i));
  assert(c.name(id) == big && c.intern(big) == id);
}
```

---

## 3. Solution

[`solution.cpp`](solution.cpp): one class per step (`InternerA`, `InternerB`, `InternerC`) plus the extra (`InternerConcurrent`) and the broken version (`InternerBroken`), all tested in its `main()`. In your file they're all `Interner`. Run the broken one under AddressSanitizer with `clang++ -std=c++20 -fsanitize=address solution.cpp && ./a.out trap`.

- **Step 1:** `unordered_map<std::string, Id>` plus `vector<std::string>` for the reverse lookup. Works, but `std::string(s)` allocates on every lookup (for anything past the small-string buffer) and every name is stored twice.
- **Step 2:** store each string once in a `std::deque<std::string>` and key the map by `string_view`s into it. `deque::push_back` never moves existing elements, so the views stay valid. Look up first; only a miss allocates.
- **Step 3:** copy characters into 64 KB blocks that are never freed or moved; strings bigger than a quarter of a block get their own allocation. The map and the `names_` vector hold `string_view`s into the blocks (the vector may move its views; the characters stay put).
- **Extra:** a `std::shared_mutex`. Look up under a `shared_lock`; on a miss take a `unique_lock` and check again before inserting.

Other designs that are fine: `std::vector<std::unique_ptr<std::string>>` (the strings themselves never move); `reserve()` when the number of symbols is known up front; keeping `unordered_map<std::string, Id>` and looking it up with a `string_view` through a transparent hash (C++20 heterogeneous lookup).

---

## 4. What you may run into

**Common mistakes**
- Map keyed by `string_view`s into a `std::vector<std::string>`. When the vector grows it moves its strings. A long string keeps its characters on the heap, so the view survives; a short one (up to 15 characters in libstdc++) keeps them inside the string object, so every view dangles. Tickers are short. AddressSanitizer reports heap-use-after-free on the next lookup.
- Returning a `string_view` into a temporary.
- In the threaded version, inserting after the shared lock is released without checking again.

**Questions and answers**
- *Why do long names survive the vector growing?* Moving a long string moves only its heap pointer, so the characters stay put. That difference is why the bug hides in tests.
- *How long is the `string_view` from `name()` valid?* As long as the interner lives, because the deque (or the arena) never moves or frees its strings. That promise belongs in the comment above `name()`.
- *A million symbols: what does each cost in memory?* A string object (32 bytes), heap storage if longer than 15 characters, a hash node and a deque slot. Packing the characters into big blocks cuts that, but only matters at that scale.
- *Why `uint32_t` and not `size_t` for the id?* Either is fine; what matters is the reason. `size_t` matches what containers return, so no cast. `uint32_t` allows about 4 billion symbols and halves the id's size, which matters wherever ids are stored in bulk: `{int64 ts; double price; id; uint32 qty}` is 24 bytes with a `uint32_t` id and 32 with a `size_t` one. With `uint32_t`, cast from `size()` explicitly, ideally with a check that the count stays below the limit.
- *In the threaded version, why check twice?* Between releasing the shared lock and taking the exclusive one, another thread may have interned the same string. Without the second check one string gets two ids.
- *Why not upgrade the shared lock in place?* Two readers trying to upgrade would wait for each other forever, so release and re-take, and that gap is why the second check exists.
- *Is the `string_view` from `name()` still safe after unlocking?* Yes: deque elements never move.

**Extras, if there's time**
- Many threads, mostly hits (in the solution, tested with 4 threads that must all see the same ids). A plain `std::mutex` is simpler and correct but makes every lookup take turns. A `shared_mutex` costs more per lock and its internal counter is one cache line every reader writes to, so under heavy contention a sharded set of plain mutexes can be faster. Measure before choosing.

  Test to add:

  ```cpp
  #include <thread>
  #include <vector>

  {
    Interner in;
    std::vector<std::thread> ts;
    std::vector<std::vector<Id>> got(4);
    for (int t = 0; t < 4; ++t)
      ts.emplace_back([&, t] {
        for (int i = 0; i < 2000; ++i) got[t].push_back(in.intern("s" + std::to_string(i % 500)));
      });
    for (auto& th : ts) th.join();
    for (int t = 1; t < 4; ++t) assert(got[t] == got[0]);  // every thread saw the same ids
    assert(in.name(got[0][7]) == "s7");
  }
  ```

- "Callers keep mixing up symbol ids with ordinary integers. Make that impossible." A `Symbol` class with a private constructor (only the table creates one), a defaulted `<=>`, a `std::hash` specialisation and `name()`; no conversion to or from `int`. Symbols from different tables compare unequal if the comparison includes the table pointer, and a `Symbol` that outlives its table dangles. It's 16 bytes with the table pointer; `enum class Symbol : uint32_t {}` is the simplest strong type at 4 bytes, but has no `name()` of its own. Not in the solution file.

# Undo and Redo

Design: undo/redo stacks, merging typing, choosing a representation, capping history. About 20–25 minutes.

| Step | Ask for | Minutes |
| --- | --- | --- |
| 1 | `undo()` and `redo()` | 0–8 |
| 2 | One undo per word, not per letter | 8–15 |
| 3 | Representing edits; a memory cap on history | 15–22 |
| Extra | Grouping many edits into one undo; two people editing at once | spare time |

---

## 1. Send this

> A text editor supports `insert(pos, text)` and `erase(pos, length)`. Add `undo()` and `redo()`. Make the test in `main()` pass, and add tests as you go.

Build and run: `clang++ -std=c++20 -pthread starter.cpp && ./a.out`. No output means every `assert` passed.

```cpp
#include <cassert>
#include <string>

class Editor {
 public:
  void insert(size_t pos, const std::string& s) { text_.insert(pos, s); }
  void erase(size_t pos, size_t len) { text_.erase(pos, len); }
  bool undo() { return false; }  // TODO: reverse the last edit; false if there's nothing to undo
  bool redo() { return false; }  // TODO: re-apply the last undone edit
  const std::string& text() const { return text_; }
 private:
  std::string text_;
};

// ---- Tests ----
int main() {
  Editor ed;
  ed.insert(0, "hello");
  ed.insert(5, " world");
  ed.erase(0, 1);
  assert(ed.text() == "ello world" && "insert() and erase() should apply edits to the text");
  assert(ed.undo() && ed.text() == "hello world" && "undo() should revert the most recent edit");
  assert(ed.undo() && ed.text() == "hello" && "undo() should revert the most recent edit");
  assert(ed.redo() && ed.text() == "hello world" && "redo() should reapply the last undone edit");
}
```

Once that passes, add these lines to the end of the same test:

```cpp
ed.insert(0, ">");                      // a new edit clears redo
assert(!ed.redo() && ed.text() == ">hello world" && "insert() should clear the redo history");
while (ed.undo()) {}
assert(ed.text().empty() && !ed.undo() && "undo() should return false once all edits are undone");
```

**If stuck** (smallest nudge first)
- What would you need to remember about an edit to reverse it later?
- Keep past edits in a list; undo takes the newest. Where does it go so redo can find it?
- Two stacks of edits; an erase must save the text it removed, so undo can insert it back.

**Watch for**
- An erase that doesn't record the erased text, so it can't be undone.
  ```cpp
  text_.erase(pos, len);
  undo_.push_back({false, pos, len});  // ✗ records how much, not what
  ```
- Forgetting to clear redo after a new edit.
  ```cpp
  void insert(size_t pos, const std::string& s) {
    text_.insert(pos, s);
    undo_.push_back({true, pos, s});  // ✗ redo_ never cleared
  }
  ```
- `undo` and `redo` that don't move the edit between the two stacks.
  ```cpp
  Edit e = undo_.back();
  undo_.pop_back();
  apply(inverse(e));  // ✗ never pushed onto redo_
  ```

**Other solutions that are fine**
- Full copy of the text after every edit: simple, but memory grows with document size × edits (what does a 10 MB file cost?).
- Command pattern with execute and undo methods: the same two stacks, each edit reversing itself.

**Ask**
- *Why does a new edit clear the redo stack?* Redo entries were recorded against a text that no longer exists; re-applying them after a different edit would put text in the wrong place. (Some editors keep an undo tree instead of discarding the branch.)

---

## 2. Then send these, one at a time

### Step 2: one undo step per word

> Undoing letter by letter is annoying. Make one undo remove a whole word.

Expected shape: add `size_t history() const`, the number of steps that can be undone.

Test to add:

```cpp
{
  Editor ed;
  for (char c : std::string("hello")) ed.insert(ed.text().size(), std::string(1, c));  // typing
  ed.insert(ed.text().size(), " ");
  for (char c : std::string("you")) ed.insert(ed.text().size(), std::string(1, c));
  assert(ed.text() == "hello you" && ed.history() == 3 && "insert() should merge consecutive typing into one history step");  // "hello", " ", "you"
  assert(ed.undo() && ed.text() == "hello " && "undo() should revert a merged run of typing as one step");
  assert(ed.undo() && ed.undo() && ed.text().empty() && "undo() should revert each merged step back to empty text");
  assert(ed.redo() && ed.text() == "hello" && "redo() should reapply a merged run of typing as one step");
  ed.erase(0, 1);
  assert(ed.text() == "ello" && !ed.redo() && "erase() should apply and clear the redo history");
  assert(ed.undo() && ed.text() == "hello" && "undo() should revert the most recent edit");
}
```

**If stuck** (smallest nudge first)
- When should a new letter join the previous undo step instead of starting its own?
- Look at the newest undo entry: if it's an insert ending exactly where this one starts, extend it.
- Keep a flag for whether that step is still open; a space, an erase, undo or redo closes it.

**Watch for**
- Merging without a clear, stated rule for when a merge ends.
  ```cpp
  if (last && last->pos + last->s.size() == pos) {
    last->s += s;  // ✗ never ends: "hello you" is one step
  ```
- A merged insert that extends the last step but forgets to clear redo.
  ```cpp
  if (last && last->pos + last->s.size() == pos && s != " ") {
    last->s += s;
    return;  // ✗ skips redo_.clear()
  }
  ```

**Ask**
- *What should end a merge?* A design choice to state: a space or punctuation, moving the cursor (an insert that isn't right after the last one), a pause in typing (a timestamp on the step), or any other kind of edit. Real editors combine several.

### Step 3: representing edits, and a memory cap

> The history uses too much memory. Cap it. And how are you representing an edit: would you choose differently?

Expected shape: `explicit Editor(size_t max_history = 1000)`.

Test to add:

```cpp
{
  Editor ed(2);  // history capped at 2 steps
  ed.insert(0, "a"); ed.insert(0, "b"); ed.insert(0, "c");  // each at the front: no merging
  assert(ed.text() == "cba" && ed.history() == 2 && "history() should be capped at the configured limit");
  assert(ed.undo() && ed.undo() && !ed.undo() && ed.text() == "a" && "undo() should stop once the oldest step was dropped by the cap");
}
```

**If stuck** (smallest nudge first)
- When history is full, which step is least worth keeping?
- Drop the oldest; which container removes from the front cheaply?
- There are exactly two kinds of edit: which C++ type holds one of a fixed set, so undo and redo can share one apply?

**Watch for**
- Storing the whole text per edit without seeing the cost.
  ```cpp
  undo_.push_back(text_);  // ✗ copies the whole document per keystroke
  ```
- No opinion when asked to choose between designs.

**Other solutions that are fine**
- Base class with virtual `apply` and `revert`, held by `unique_ptr`: open to new edit types without touching existing code; one allocation per edit and a virtual call.
- Cap by bytes rather than steps: fairer when some edits are huge (pasting a 50 MB file); needs a running byte count.

**Ask**
- *Variant or inheritance: which would you choose here?* The set of edit kinds is small and fixed, so a variant is simpler and avoids an allocation per keystroke. If plugins needed to add their own edit types, inheritance would be the better fit.

### Extra: grouping edits, and two people editing at once

> Group a find-and-replace of 500 matches into one undo. Then: two people edit the same document at once. Does undo still work?

**If stuck** (smallest nudge first)
- What if one undo step could hold several edits?
- `begin_group()` and `end_group()` that collect the edits in between.
- Those edits become one compound step, reverted newest first.

**Watch for**
- Writing code for the two-people question: it's discussion only.

**Ask**
- *Two people edit the same document at once. Does undo still work?* Not as written: positions shift under each other's edits. Collaborative editors transform positions (operational transformation) or use CRDTs.

---

## 3. Solution

[`solution.cpp`](solution.cpp): `EditorA` for step 1, and `Editor` for steps 2 and 3, all tested in its `main()`.

- **Step 1:** two stacks; each edit records enough to reverse it, and a new edit clears redo.
- **Step 2:** an insert right after the previous one extends that step until a space, erase, undo or redo closes it.
- **Step 3:** `std::variant<Insert, Erase>` applied by one shared `std::visit`; `std::deque` stacks drop the oldest step cheaply.
- **Extra:** a group is one compound step holding many edits (not in `solution.cpp`).

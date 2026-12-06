# Undo and Redo

Design: undo/redo stacks, merging typing, choosing a representation, capping history. About 20–25 minutes.

| Step | Ask for | Minutes |
| --- | --- | --- |
| 1 | `undo()` and `redo()` | 0–8 |
| 2 | One undo per word, not per letter | 8–15 |
| 3 | Representing edits; a memory cap on history | 15–22 |
| Extra | Grouping many edits into one undo; two people editing at once | spare time |

Build and run: `clang++ -std=c++20 -pthread starter.cpp && ./a.out`. No output means every `assert` passed.

---

## Step 1 — `undo()` and `redo()` (0–8 min)

**Send:**

> A text editor supports `insert(pos, text)` and `erase(pos, length)`. Add `undo()` and `redo()`. Make the test in `main()` pass, and add tests as you go.

**Starter file** (send with the prompt):

```cpp
#include <cassert>
#include <string>

// TODO: write a class Editor holding a string.
// insert(pos, s) and erase(pos, len) edit it; text() returns it.
// undo() reverses the last edit and redo() re-applies the last undone one;
// both return false when there's nothing to do.

int main() {
  // TEST 1: undo and redo
  {
    Editor ed;
    ed.insert(0, "world");
    ed.insert(0, "hello ");
    ed.erase(0, 1);
    assert(ed.text() == "ello world" && "insert() and erase() should apply edits to the text");
    assert(ed.undo() && ed.text() == "hello world" && "undo() should revert the most recent edit");
    assert(ed.undo() && ed.text() == "world" && "undo() should revert the most recent edit");
    assert(ed.redo() && ed.text() == "hello world" && "redo() should reapply the last undone edit");
    ed.insert(0, ">");  // a new edit clears redo
    assert(!ed.redo() && ed.text() == ">hello world" && "insert() should clear the redo history");
    while (ed.undo()) {
    }
    assert(ed.text() == "" && !ed.undo() && "undo() should return false once all edits are undone");
  }
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. What would you need to remember about an edit to reverse it later?
2. Keep past edits in a list; undo takes the newest. Where does it go so redo can find it?
3. Two stacks of edits; an erase must save the text it removed, so undo can insert it back.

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
- **Why does a new edit clear the redo stack?**<br>Redo entries were recorded against a text that no longer exists; re-applying them after a different edit would put text in the wrong place. (Some editors keep an undo tree instead of discarding the branch.)

</details>

---

## Step 2 — One undo step per word (8–15 min)

**Send:**

> Undoing letter by letter is annoying. Make one undo remove a whole word.

Expected shape: add `size_t history() const`, the number of steps that can be undone.

Test to add:

```cpp
// TEST 2: one undo step per word
{
  Editor ed;
  for (char c : std::string("hello")) {
    ed.insert(ed.text().size(), std::string(1, c));  // typing
  }
  ed.insert(ed.text().size(), " ");
  for (char c : std::string("you")) {
    ed.insert(ed.text().size(), std::string(1, c));
  }
  // three steps: "hello", " ", "you"
  assert(ed.text() == "hello you" && ed.history() == 3 &&
         "insert() should merge consecutive typing into one history step");
  assert(ed.undo() && ed.text() == "hello " &&
         "undo() should revert a merged run of typing as one step");
  assert(ed.undo() && ed.undo() && ed.text().empty() &&
         "undo() should revert each merged step back to empty text");
  assert(ed.redo() && ed.text() == "hello" &&
         "redo() should reapply a merged run of typing as one step");
  ed.erase(0, 1);
  assert(ed.text() == "ello" && !ed.redo() && "erase() should apply and clear the redo history");
  assert(ed.undo() && ed.text() == "hello" && "undo() should revert the most recent edit");
}
// END TEST 2
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. When should a new letter join the previous undo step instead of starting its own?
2. Look at the newest undo entry: if it's an insert ending exactly where this one starts, extend it.
3. Keep a flag for whether that step is still open; a space, an erase, undo or redo closes it.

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
- **What should end a merge?**<br>A design choice to state: a space or punctuation, moving the cursor (an insert that isn't right after the last one), a pause in typing (a timestamp on the step), or any other kind of edit. Real editors combine several.

</details>

---

## Step 3 — Representing edits, and a memory cap (15–22 min)

**Send:**

> The history uses too much memory. Cap it. And how are you representing an edit: would you choose differently?

Expected shape: `explicit Editor(size_t max_history = 1000)`.

Test to add:

```cpp
// TEST 3: a memory cap on history
{
  Editor ed(2);  // history capped at 2 steps
  ed.insert(0, "a");
  ed.insert(0, "b");
  ed.insert(0, "c");  // each at the front: no merging
  assert(ed.text() == "cba" && ed.history() == 2 &&
         "history() should be capped at the configured limit");
  assert(ed.undo() && ed.undo() && !ed.undo() && ed.text() == "a" &&
         "undo() should stop once the oldest step was dropped by the cap");
}
// END TEST 3
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. When history is full, which step is least worth keeping?
2. Drop the oldest; which container removes from the front cheaply?
3. There are exactly two kinds of edit: which C++ type holds one of a fixed set, so undo and redo can share one apply?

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
- **Variant or inheritance: which would you choose here?**<br>The set of edit kinds is small and fixed, so a variant is simpler and avoids an allocation per keystroke. If plugins needed to add their own edit types, inheritance would be the better fit.

</details>

---

## Extra — Grouping edits, and two people editing at once

**Send:**

> Group a find-and-replace of 500 matches into one undo. Then: two people edit the same document at once. Does undo still work?

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. What if one undo step could hold several edits?
2. `begin_group()` and `end_group()` that collect the edits in between.
3. Those edits become one compound step, reverted newest first.

**Watch for**
- Writing code for the two-people question: it's discussion only.

**Ask**
- **Two people edit the same document at once. Does undo still work?**<br>Not as written: positions shift under each other's edits. Collaborative editors transform positions (operational transformation) or use CRDTs.

</details>

---

## Solution

[`solution.cpp`](solution.cpp): `EditorA` for step 1, and `Editor` for steps 2 and 3, all tested in its `main()`.

- **Step 1:** two stacks; each edit records enough to reverse it, and a new edit clears redo.
- **Step 2:** an insert right after the previous one extends that step until a space, erase, undo or redo closes it.
- **Step 3:** `std::variant<Insert, Erase>` applied by one shared `std::visit`; `std::deque` stacks drop the oldest step cheaply.
- **Extra:** a group is one compound step holding many edits (not in `solution.cpp`).

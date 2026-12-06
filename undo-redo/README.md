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
  assert(ed.text() == "ello world");
  assert(ed.undo() && ed.text() == "hello world");
  assert(ed.undo() && ed.text() == "hello");
  assert(ed.redo() && ed.text() == "hello world");
}
```

Once that passes, add these lines to the end of the same test:

```cpp
ed.insert(0, ">");                      // a new edit clears redo
assert(!ed.redo() && ed.text() == ">hello world");
while (ed.undo()) {}
assert(ed.text().empty() && !ed.undo());
```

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
  assert(ed.text() == "hello you" && ed.history() == 3);  // "hello", " ", "you"
  assert(ed.undo() && ed.text() == "hello ");
  assert(ed.undo() && ed.undo() && ed.text().empty());
  assert(ed.redo() && ed.text() == "hello");
  ed.erase(0, 1);
  assert(ed.text() == "ello" && !ed.redo());
  assert(ed.undo() && ed.text() == "hello");
}
```

### Step 3: representing edits, and a memory cap

> The history uses too much memory. Cap it. And how are you representing an edit: would you choose differently?

Expected shape: `explicit Editor(size_t max_history = 1000)`.

Test to add:

```cpp
{
  Editor ed(2);  // history capped at 2 steps
  ed.insert(0, "a"); ed.insert(0, "b"); ed.insert(0, "c");  // each at the front: no merging
  assert(ed.text() == "cba" && ed.history() == 2);
  assert(ed.undo() && ed.undo() && !ed.undo() && ed.text() == "a");  // the oldest step was dropped
}
```

---

## 3. Solution

[`solution.cpp`](solution.cpp): `EditorA` for step 1, and `Editor` for steps 2 and 3, all tested in its `main()`.

- **Step 1:** two stacks of edits. Each edit records enough to apply it and to reverse it: an erase stores the text it removed. `undo` pops from the undo stack, applies the inverse, pushes onto redo; `redo` does the reverse. A new edit clears the redo stack.
- **Step 2:** an insert right after the previous insert extends that step instead of adding one. A space ends the word, so the next letter starts a new step; an erase, undo or redo also closes the merge.
- **Step 3:** edits are a `std::variant<Insert, Erase>`, applied with one `std::visit` that undo and redo share. The stacks are `std::deque`s, so dropping the oldest step when past `max_history` is cheap.

Other designs that are fine: storing a full copy of the text after every edit (simple, but memory grows with document size × edits: worth asking what that costs for a 10 MB file); the command pattern with execute and undo methods; for step 3, a base class with virtual `apply` and `revert` held by `unique_ptr` (open to new edit types without touching existing code, but one allocation per edit and a virtual call); capping by bytes rather than steps (fairer when some edits are huge, like pasting a 50 MB file; needs a running byte count).

---

## 4. What you may run into

**Common mistakes**
- An erase that doesn't record the erased text, so it can't be undone.
- Forgetting to clear redo after a new edit.
- `undo` and `redo` that don't move the edit between the two stacks.
- Storing the whole text per edit without seeing the cost.
- No opinion when asked to choose between designs.

**Questions and answers**
- *Why does a new edit clear the redo stack?* Redo entries were recorded against a text that no longer exists; re-applying them after a different edit would put text in the wrong place. (Some editors keep an undo tree instead of discarding the branch.)
- *What should end a merge?* A design choice to state: a space or punctuation, moving the cursor (an insert that isn't right after the last one), a pause in typing (a timestamp on the step), or any other kind of edit. Real editors combine several.
- *Variant or inheritance: which would you choose here?* The set of edit kinds is small and fixed, so a variant is simpler and avoids an allocation per keystroke. If plugins needed to add their own edit types, inheritance would be the better fit.

**Extras, if there's time**
- "Group a find-and-replace of 500 matches into one undo": `begin_group()` and `end_group()` that collect edits into one compound step.
- "Two people edit the same document at once. Does undo still work?" Not as written: positions shift under each other's edits. Collaborative editors transform positions (operational transformation) or use CRDTs. Discussion only.

# C++ exercises

Small, staged C++ exercises. Each folder has the same three files:

| File | What it is |
| --- | --- |
| `README.md` | **Read this first.** One `## Step` section per step: the prompt to **send**, then the code (the starter file for step 1, tests to paste in after that). Under each step, a folded **Helping** section: hints in order, what to watch for (with small examples), other solutions that are fine, questions to ask. |
| `starter.cpp` | The file to hand out: code on top, tests in `main()` below. Fails until step 1 is done. |
| `solution.cpp` | Worked solution, one class or function per step, all tested in its `main()`. |

| Exercise | Focus | Time |
| --- | --- | --- |
| [timer-scheduler](timer-scheduler) | Picking containers for the real operations, callbacks that change state | 25 min |
| [object-cache](object-cache) | `shared_ptr` / `weak_ptr`, loading once under concurrency | 25 min |
| [event-bus](event-bus) | Changing a container while iterating it, RAII subscriptions | 25 min |
| [rate-limiter](rate-limiter) | Time and memory trade-offs, when state is safe to drop | 20 min |
| [string-interner](string-interner) | Storage choice and the dangling `string_view` trap | 10–15 min |
| [bounded-queue](bounded-queue) | Condition variables, shutdown with `close()` | 25 min |
| [record-reader](record-reader) | Safe byte-level parsing, checksums, torn writes | 15–20 min |
| [join-two-inputs](join-two-inputs) | Two-pointer loops, duplicate keys, hash vs sort-merge | 15–20 min |
| [retry-with-backoff](retry-with-backoff) | Careful loops, deadlines, error classification, testable time | 15–20 min |
| [write-all-read-full](write-all-read-full) | Short writes, `EINTR`, RAII files, durable file replacement | 15–20 min |
| [undo-redo](undo-redo) | Reversible operations, merging edits, bounded history | 20–25 min |

### Short exercises (5–10 minutes)

| Exercise | Focus | Time |
| --- | --- | --- |
| [counter](counter) | Static members, object lifetimes, one count per type | 10 min |
| [scope-guard](scope-guard) | RAII beyond memory, move-only types, `noexcept` destructors | 10 min |
| [unique-fd](unique-fd) | The rule of five: a move-only file descriptor | 10 min |
| [type-id](type-id) | A small number per type, assigned on first use | 5 min |
| [singleton](singleton) | Thread-safe first use, static initialisation order | 5–10 min |
| [shared-ptr](shared-ptr) | Reference counting, copy and move, atomic counts | 10 min |

## Build

```sh
clang++ -std=c++20 -pthread starter.cpp && ./a.out   # no output = all asserts passed
./run_tests.sh                                       # every solution under ASan + UBSan
```

`retry-with-backoff` needs `-std=c++23` (`std::expected`).

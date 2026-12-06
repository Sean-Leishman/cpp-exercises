# Record Reader

Storage: replay a write-ahead log safely. Bounds, byte order, checksums, a torn tail after a crash. About 20 minutes.

| Step | Ask for | Minutes |
| --- | --- | --- |
| 1 | Split the log into records, checking every bound | 0–8 |
| 2 | Verify each record's checksum | 8–12 |
| 3 | The power failed mid-write: recover what's valid | 12–20 |
| Extra | Read a large file in fixed chunks; records span chunks | spare time |

Build and run: `clang++ -std=c++20 -pthread starter.cpp && ./a.out`. No output means every `assert` passed.

---

## Step 1 — Split the log into records, checking every bound (0–8 min)

**Send:**

> A database appends every change to a log file before applying it. Each record is a 4-byte length, a 4-byte checksum of the payload, then the payload, all little-endian. On restart we read the log back. Write the reader. The helpers at the top are provided; you write `Parse()`. Make the test in `main()` pass, and add tests as you go.

**Starter file** (send with the prompt):

```cpp
// Log format: each record is [u32 length][u32 crc32 of payload][payload], little-endian.
#include <array>
#include <cassert>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// ---- provided ----------------------------------------------------------------
// Reads a little-endian u32 at log[pos]. The caller must check pos + 4 <= log.size().
uint32_t ReadU32(std::string_view log, size_t pos) {
  auto b = [&](size_t i) { return uint32_t(static_cast<unsigned char>(log[pos + i])); };
  return b(0) | b(1) << 8 | b(2) << 16 | b(3) << 24;
}
uint32_t Crc32(std::string_view data) {  // standard CRC-32
  static const auto table = [] {
    std::array<uint32_t, 256> t{};
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k) {
        c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      }
      t[i] = c;
    }
    return t;
  }();
  uint32_t c = 0xFFFFFFFFu;
  for (unsigned char ch : data) {
    c = table[(c ^ ch) & 0xff] ^ (c >> 8);
  }
  return c ^ 0xFFFFFFFFu;
}
void AppendRecord(std::string& log, std::string_view payload) {
  auto le32 = [&](uint32_t v) {
    for (int i = 0; i < 4; ++i) {
      log.push_back(char(v >> (8 * i)));
    }
  };
  le32(static_cast<uint32_t>(payload.size()));
  le32(Crc32(payload));
  log.append(payload);
}
// ------------------------------------------------------------------------------

// TODO: write Parse(log): return every record's payload, in order.

int main() {
  // TEST 1: split the log into records
  std::string log;
  AppendRecord(log, "put AAPL 189.5");
  AppendRecord(log, "del MSFT");
  auto recs = Parse(log);
  assert(recs.size() == 2 && recs[0] == "put AAPL 189.5" && recs[1] == "del MSFT" &&
         "Parse() should return both records in order");
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. Once you've read one record, where does the next one start?
2. Read the length at `pos`, take that many bytes after the 8-byte header, move on.
3. Loop: `len = ReadU32(log, pos)`, payload is `log.substr(pos + 8, len)`, then `pos += 8 + len`.

**Watch for**
- Reading the length with `*reinterpret_cast<const uint32_t*>`: unaligned access and a strict-aliasing violation, both undefined behaviour.
  ```cpp
  // ✗ unaligned, breaks aliasing: UB
  uint32_t len = *reinterpret_cast<const uint32_t*>(log.data() + pos);
  ```
- Ignoring byte order.
  ```cpp
  uint32_t len;
  std::memcpy(&len, log.data() + pos, 4);  // ✗ host byte order, not little-endian
  ```

**Other solutions that are fine**
- `std::memcpy` into a `uint32_t` plus a byte swap on big-endian machines (`std::endian`, `std::byteswap` in C++23): defined, same single load.
- Returning offsets or `string_view`s instead of copies: no copying of payloads.
- An iterator or callback per record instead of a vector: no need to hold every record at once.

**Ask**
- **Why not just cast the bytes to a `uint32_t` pointer?**<br>The address may not be 4-byte aligned, and reading a char buffer through a `uint32_t` pointer breaks strict aliasing: undefined behaviour, even if x86 usually tolerates it. `memcpy`, or shifts, is defined and compiles to the same load; the byte order must be explicit too.

</details>

---

## Step 1, continued — Bad input

**Send:**

> What happens if the log is cut off part-way through a record, or a length field is garbage? Check every bound, and never trust a length read from disk.

Expected shape: `std::optional<std::vector<std::string>> Parse(std::string_view log)`, `nullopt` if the buffer isn't a whole number of valid-length records.

Replace the step 1 test with this one. It runs the step 1 check through the `optional`, then adds an empty record, a 5000-byte one, a truncated log and a length of 4 GB:

```cpp
// TEST 1b: bad input
{
  std::string short_log;
  AppendRecord(short_log, "put AAPL 189.5");
  AppendRecord(short_log, "del MSFT");
  auto recs = Parse(short_log);
  assert(recs && recs->size() == 2 && (*recs)[0] == "put AAPL 189.5" &&
         (*recs)[1] == "del MSFT" && "Parse() should return both records in order");

  std::string log;
  AppendRecord(log, "put AAPL 189.5");
  AppendRecord(log, "");
  AppendRecord(log, std::string(5000, 'x'));
  AppendRecord(log, "del MSFT");

  auto a = Parse(log);
  assert(a && a->size() == 4 && (*a)[0] == "put AAPL 189.5" && (*a)[1].empty() &&
         "Parse() should return all 4 records, including the empty one");
  assert(!Parse(std::string_view(log).substr(0, log.size() - 3)) &&
         "Parse() should reject a truncated log");
  std::string garbage = log;
  garbage[0] = garbage[1] = garbage[2] = garbage[3] = '\xff';  // length = 4 GB
  assert(!Parse(garbage) && "Parse() should reject a huge length without allocating it");
}
// END TEST 1b
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. Before each read, how many bytes must be left in the buffer?
2. Check there's room for the header, then that the payload fits, and don't believe the length just because it's in the file.
3. Test `len > size - pos - 8` (a subtraction can't overflow) and reject any length over a sanity limit such as 16 MB.

**Watch for**
- Checking `pos + 8 + len <= size`, which can overflow.
  ```cpp
  if (pos + 8 + len > log.size()) {
    return std::nullopt;  // ✗ the sum can wrap and pass
  }
  ```
- Trusting a garbage length: allocating 4 GB, or reading past the buffer.
  ```cpp
  uint32_t len = ReadU32(log, pos);
  out.emplace_back(log.data() + pos + 8, len);  // ✗ unchecked len: 4 GB, past the end
  ```

**Ask**
- **Why the 16 MB limit?**<br>A corrupt length could be 4 billion. Never trust lengths read from disk or the network.

</details>

---

## Step 2 — Checksums (8–12 min)

**Send:**

> Disks and memory occasionally flip bits. Check every record's CRC-32.

Read the stored CRC from bytes 4–7, compute `Crc32(payload)`, compare. The tests for a bad checksum come with step 3, because what to do about one depends on where it is.

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. What has to be true of a payload before you accept its record?
2. The header already holds a CRC, and `Crc32` computes one.
3. One comparison per record: `Crc32(payload) != ReadU32(log, pos + 4)` means it's damaged.

**Ask**
- **Why a checksum per record rather than one for the whole file?**<br>The log is appended forever and replayed record by record. A per-record checksum says exactly which record is bad and keeps everything before it; a whole-file one would need rewriting on every append and couldn't say where the damage is.
- **CRC or a cryptographic hash?**<br>A CRC detects accidental corruption cheaply (CPUs have instructions for CRC-32C); a hash like SHA-256 is for deliberate tampering and costs far more.

</details>

---

## Step 3 — The power failed mid-write (12–20 min)

**Send:**

> The machine lost power while appending. What can the end of the file look like, and what should the reader do?

Expected shape:

```cpp
enum class Status { Clean, TornTail, Corrupt };
struct ReplayResult {
  std::vector<std::string> records;
  size_t valid_bytes = 0;  // truncate the file here before appending again
  Status status = Status::Clean;
};
ReplayResult Replay(std::string_view log);
```

Tests to add:

```cpp
// TEST 3: the power failed mid-write
{
  std::string log;
  AppendRecord(log, "put AAPL 189.5");
  AppendRecord(log, "");
  AppendRecord(log, std::string(5000, 'x'));
  AppendRecord(log, "del MSFT");
  constexpr size_t kHeader = 8;

  // Clean
  auto r = Replay(log);
  assert(r.status == Status::Clean && r.records.size() == 4 && r.valid_bytes == log.size() &&
         "Replay() should read a clean log fully and report Clean");

  // Torn tail: every possible crash point inside the last record
  size_t last_start = log.size() - (kHeader + 8);
  for (size_t cut = last_start + 1; cut < log.size(); ++cut) {
    auto t = Replay(std::string_view(log).substr(0, cut));
    assert(t.status == Status::TornTail && t.records.size() == 3 && t.valid_bytes == last_start &&
           "Replay() should treat a cut inside the last record as a torn tail");
  }

  // Bad checksum on the last record = torn; in the middle = corrupt
  std::string bad_last = log;
  bad_last.back() ^= 1;
  assert(Replay(bad_last).status == Status::TornTail &&
         "Replay() should treat a bad checksum on the last record as torn");
  std::string bad_mid = log;
  bad_mid[kHeader + 2] ^= 1;  // inside the first payload
  auto m = Replay(bad_mid);
  assert(m.status == Status::Corrupt && m.records.empty() && m.valid_bytes == 0 &&
         "Replay() should report a bad checksum mid-log as Corrupt, keep nothing");
}
// END TEST 3
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. If the power fails during an append, which record can be incomplete?
2. Keep everything before the first bad record and report where the good data ends; a bad record at the end means something different from one in the middle.
3. Short header or short payload is torn; a bad checksum on the last record is torn too; a bad checksum mid-log, or a length over the limit, is corrupt.

**Watch for**
- Crashing, or throwing away the whole log, on a torn tail.
  ```cpp
  if (left < 8) {
    throw std::runtime_error("short header");  // ✗ restart fails on a torn tail
  }
  if (len > left - 8) {
    return {};  // ✗ drops every good record
  }
  ```
- Silently skipping corruption in the middle: someone must look before data is lost.
  ```cpp
  if (Crc32(payload) != ReadU32(log, pos + 4)) {
    pos += 8 + len;
    continue;
  }  // ✗ drops it, still reports Clean
  ```

**Other solutions that are fine**
- A loop that just breaks at the first short or bad record and returns `valid_bytes`: simpler; telling torn from corrupt is the fuller version.
- Skipping the bad record and carrying on: only if records are independent and losing one is acceptable; needs a way to find the next record (fixed-size blocks, or a magic marker).

**Ask**
- **Is it safe to drop the torn record?**<br>Yes, if the writer only reported success after `fsync` returned: a torn record was never acknowledged. That's why the order is append, fsync, then reply.
- **Why truncate to `valid_bytes` before appending again?**<br>Otherwise new records land after the garbage, and the next replay stops at the garbage and loses them all.
- **How can a complete-looking record at the end have a bad checksum?**<br>The disk or page cache may write the pages of one write out of order, so the length reaches disk while part of the payload doesn't. That's why a bad checksum on the last record counts as torn, not corrupt.

</details>

---

## Extra — A large file in chunks

**Send:**

> The log is 50 GB. Read it with a fixed 4 KB buffer.

Expected shape: `ReplayFile(path, chunk)`, returning a `ReplayResult`.

Test to add:

```cpp
#include <cstdio>

// TEST EXTRA: a large file in chunks
{
  std::string log;
  AppendRecord(log, "put AAPL 189.5");
  AppendRecord(log, "");
  AppendRecord(log, std::string(5000, 'x'));
  AppendRecord(log, "del MSFT");
  size_t last_start = log.size() - (8 + 8);  // last record: 8-byte header + "del MSFT"

  // File read in small chunks, records spanning chunk boundaries, torn tail
  const char* path = "wal_test.log";
  std::string torn = log.substr(0, log.size() - 5);
  std::FILE* f = std::fopen(path, "wb");
  std::fwrite(torn.data(), 1, torn.size(), f);
  std::fclose(f);
  auto fr = ReplayFile(path, 7);
  assert(fr.status == Status::TornTail && fr.records.size() == 3 &&
         fr.valid_bytes == last_start &&
         "ReplayFile() should stop at the torn tail across chunk boundaries");
  assert(fr.records[2].size() == 5000 &&
         "ReplayFile() should reassemble a record spanning many chunks");
  std::remove(path);
}
// END TEST EXTRA
```

<details>
<summary><b>Helping:</b> hints, what to watch for, other solutions, questions</summary>

**If stuck** (smallest nudge first)
1. What happens to a record that starts near the end of one chunk?
2. Keep its unfinished bytes and add the next chunk to them before parsing again.
3. Carry the leftover bytes forward, append each chunk, parse again; at end of file whatever is left is the tail.

**Other solutions that are fine**
- `mmap` the file and parse in place: simple, but a file truncated underneath can deliver `SIGBUS`.
- Read the header first, then exactly the payload size: no leftover bytes to carry between reads.

</details>

---

## Solution

[`solution.cpp`](solution.cpp): `ParseA` for step 1, `Replay` for steps 2 and 3, `ReplayFile` for the extra, all tested in its `main()`. In your file `ParseA` is `Parse`; it already returns the `optional` from step 1, continued, so the solution's step 1 test unwraps it. It writes its own `LoadLE32` instead of the starter's `ReadU32`.

- **Step 1:** check 8 bytes remain before a header, check the payload fits by subtraction, and cap lengths at 16 MB.
- **Step 2:** one comparison per record: `Crc32(payload) != stored_crc`.
- **Step 3:** stop at the first bad record, keep what's before it, return `valid_bytes`; torn at the end, corrupt in the middle.
- **Extra:** carry a spanning record's leftover bytes into the next chunk; tested with a 7-byte buffer.

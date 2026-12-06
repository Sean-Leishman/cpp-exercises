# Record Reader

Storage: replay a write-ahead log safely. Bounds, byte order, checksums, a torn tail after a crash. About 20 minutes.

| Step | Ask for | Minutes |
| --- | --- | --- |
| 1 | Split the log into records, checking every bound | 0–8 |
| 2 | Verify each record's checksum | 8–12 |
| 3 | The power failed mid-write: recover what's valid | 12–20 |
| Extra | Read a large file in fixed chunks; records span chunks | spare time |

---

## 1. Send this

> A database appends every change to a log file before applying it. Each record is a 4-byte length, a 4-byte checksum of the payload, then the payload, all little-endian. On restart we read the log back. Write the reader. The helpers at the top are provided; you write `Parse()`. Make the test in `main()` pass, and add tests as you go.

Build and run: `clang++ -std=c++20 -pthread starter.cpp && ./a.out`. No output means every `assert` passed.

```cpp
// Log format: each record is [u32 length][u32 crc32 of payload][payload], little-endian.
// Everything above the line is provided. You write Parse().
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
      for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      t[i] = c;
    }
    return t;
  }();
  uint32_t c = 0xFFFFFFFFu;
  for (unsigned char ch : data) c = table[(c ^ ch) & 0xff] ^ (c >> 8);
  return c ^ 0xFFFFFFFFu;
}
void AppendRecord(std::string& log, std::string_view payload) {
  auto le32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) log.push_back(char(v >> (8 * i))); };
  le32(static_cast<uint32_t>(payload.size()));
  le32(Crc32(payload));
  log.append(payload);
}
// ------------------------------------------------------------------------------

// TODO: return every record's payload, in order.
std::vector<std::string> Parse(std::string_view log) {
  (void)log;
  return {};
}

// ---- Tests ----
int main() {
  std::string log;
  AppendRecord(log, "put AAPL 189.5");
  AppendRecord(log, "del MSFT");
  auto recs = Parse(log);
  assert(recs.size() == 2 && recs[0] == "put AAPL 189.5" && recs[1] == "del MSFT");
}
```

---

## 2. Then send these, one at a time

### Step 1, continued: bad input

> What happens if the log is cut off part-way through a record, or a length field is garbage? Check every bound, and never trust a length read from disk.

Expected shape: `std::optional<std::vector<std::string>> Parse(std::string_view log)`, `nullopt` if the buffer isn't a whole number of valid-length records (update the starter test to `recs->size()` / `(*recs)[0]`).

Tests to add (an empty record, a 5000-byte one, a truncated log, a length of 4 GB):

```cpp
{
  std::string log;
  AppendRecord(log, "put AAPL 189.5");
  AppendRecord(log, "");
  AppendRecord(log, std::string(5000, 'x'));
  AppendRecord(log, "del MSFT");

  auto a = Parse(log);
  assert(a && a->size() == 4 && (*a)[0] == "put AAPL 189.5" && (*a)[1].empty());
  assert(!Parse(std::string_view(log).substr(0, log.size() - 3)));  // truncated
  std::string garbage = log;
  garbage[0] = garbage[1] = garbage[2] = garbage[3] = '\xff';        // length = 4 GB
  assert(!Parse(garbage));                                           // no 4 GB allocation
}
```

### Step 2: checksums

> Disks and memory occasionally flip bits. Check every record's CRC-32.

Read the stored CRC from bytes 4–7, compute `Crc32(payload)`, compare. The tests for a bad checksum come with step 3, because what to do about one depends on where it is.

### Step 3: the power failed mid-write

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

Tests to add (same four-record `log` as above):

```cpp
constexpr size_t kHeader = 8;

// Clean
auto r = Replay(log);
assert(r.status == Status::Clean && r.records.size() == 4 && r.valid_bytes == log.size());

// Torn tail: every possible crash point inside the last record
size_t last_start = log.size() - (kHeader + 8);
for (size_t cut = last_start + 1; cut < log.size(); ++cut) {
  auto t = Replay(std::string_view(log).substr(0, cut));
  assert(t.status == Status::TornTail && t.records.size() == 3 && t.valid_bytes == last_start);
}

// Bad checksum on the last record = torn; in the middle = corrupt
std::string bad_last = log;
bad_last.back() ^= 1;
assert(Replay(bad_last).status == Status::TornTail);
std::string bad_mid = log;
bad_mid[kHeader + 2] ^= 1;  // inside the first payload
auto m = Replay(bad_mid);
assert(m.status == Status::Corrupt && m.records.empty() && m.valid_bytes == 0);
```

---

## 3. Solution

[`solution.cpp`](solution.cpp): `ParseA` for step 1, `Replay` for steps 2 and 3, `ReplayFile` for the extra, all tested in its `main()`. In your file `ParseA` is `Parse`. It writes its own `LoadLE32` instead of the starter's `ReadU32`.

- **Step 1:** before reading a header, check there are 8 bytes left. Check the payload fits as a subtraction, `len > size - pos - 8`, not `pos + 8 + len > size`, which can overflow. Reject any length over a sanity limit (16 MB) so garbage never becomes a 4 GB allocation.
- **Step 2:** one comparison per record: `Crc32(payload) != stored_crc`.
- **Step 3:** stop at the first bad record, keep everything before it, and return `valid_bytes`, where the file should be truncated. Short header or short payload is a torn tail. A bad checksum on the *last* record is a torn tail too (pages written out of order); a bad checksum in the middle, or a length over the limit, is corruption.
- **Extra:** read fixed chunks, keep the unfinished bytes of a record that spans the boundary, append the next chunk and parse again; at end of file whatever is left is the tail. Tested with a 7-byte buffer.

Other designs that are fine: `std::memcpy` into a `uint32_t` plus a byte swap on big-endian machines (`std::endian`, `std::byteswap` in C++23); returning offsets or `string_view`s instead of copies; an iterator or callback per record instead of a vector. For step 3, a simpler loop that just breaks at the first short or bad record and returns `valid_bytes` is fine; telling torn from corrupt is the fuller version. Policies on a bad record:

| Policy | When it fits |
| --- | --- |
| Stop at the first bad record, truncate there (the solution, for the tail) | The usual choice: a torn tail is expected after a crash, and those writes were never acknowledged as durable |
| Stop and refuse to start on corruption in the middle (the solution) | Safest: someone must look before data is silently lost |
| Skip the bad record and carry on | Only if records are independent and losing one is acceptable; needs a way to find the next record (fixed-size blocks, or a magic marker) |

---

## 4. What you may run into

**Common mistakes**
- Reading the length with `*reinterpret_cast<const uint32_t*>`: unaligned access and a strict-aliasing violation, both undefined behaviour.
- Ignoring byte order.
- Checking `pos + 8 + len <= size`, which can overflow.
- Trusting a garbage length and allocating 4 GB, or reading past the buffer.
- Crashing, or throwing away the whole log, on a torn tail.
- Silently skipping corruption in the middle.

**Questions and answers**
- *Why not just cast the bytes to a `uint32_t` pointer?* The address may not be 4-byte aligned, and reading a char buffer through a `uint32_t` pointer breaks strict aliasing: undefined behaviour, even if x86 usually tolerates it. `memcpy`, or assembling the bytes with shifts, is defined and compiles to the same single load. The byte order must be explicit too, or the file means something different on a big-endian machine.
- *Why the 16 MB limit?* A corrupt length could be 4 billion. Never trust lengths read from disk or the network.
- *Why a checksum per record rather than one for the whole file?* The log is appended forever and replayed record by record. A per-record checksum says exactly which record is bad and keeps everything before it; a whole-file checksum would need rewriting on every append and couldn't say where the damage is.
- *CRC or a cryptographic hash?* A CRC detects accidental corruption cheaply (CPUs have instructions for CRC-32C); a hash like SHA-256 is for deliberate tampering and costs far more.
- *Is it safe to drop the torn record?* Yes, if the writer only reported success after `fsync` returned. A torn record was never acknowledged, so no client was told it's durable. That's why the order is append, fsync, then reply.
- *Why truncate to `valid_bytes` before appending again?* Otherwise new records land after the garbage, and the next replay stops at the garbage and loses them all.
- *How can a complete-looking record at the end have a bad checksum?* The disk or page cache may write the pages of one write out of order, so the length reaches disk while part of the payload doesn't. That's why the checksum covers the payload, and why a bad checksum on the last record counts as torn, not corrupt.

**Extras, if there's time**
- "The log is 50 GB. Read it with a fixed 4 KB buffer." (in the solution as `ReplayFile(path, chunk)`). Alternatives: `mmap` the file and parse in place (simple, but a file truncated underneath can deliver `SIGBUS`), or read the header first and then exactly the payload size.

  Test to add (same four-record `log`, `last_start` from step 3):

  ```cpp
  #include <cstdio>

  const char* path = "wal_test.log";
  std::string torn = log.substr(0, log.size() - 5);
  std::FILE* f = std::fopen(path, "wb");
  std::fwrite(torn.data(), 1, torn.size(), f);
  std::fclose(f);
  auto fr = ReplayFile(path, 7);
  assert(fr.status == Status::TornTail && fr.records.size() == 3 && fr.valid_bytes == last_start);
  assert(fr.records[2].size() == 5000);
  std::remove(path);
  ```

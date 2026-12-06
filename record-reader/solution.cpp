// Record reader for a write-ahead log, one function per stage.
// Record format: [u32 length][u32 crc32 of payload][payload], little-endian.
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Explicit byte order, so the file means the same thing on any machine.
static uint32_t LoadLE32(const unsigned char* p) {
  return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}
static void StoreLE32(std::string& out, uint32_t v) {
  for (int i = 0; i < 4; ++i) {
    out.push_back(static_cast<char>((v >> (8 * i)) & 0xff));
  }
}

// Standard CRC-32 (the zlib / Ethernet one), table-driven.
static uint32_t Crc32(std::string_view data) {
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
  for (unsigned char b : data) {
    c = table[(c ^ b) & 0xff] ^ (c >> 8);
  }
  return c ^ 0xFFFFFFFFu;
}

// Writer used by the tests (and the other half of the format).
void AppendRecord(std::string& log, std::string_view payload) {
  StoreLE32(log, static_cast<uint32_t>(payload.size()));
  StoreLE32(log, Crc32(payload));
  log.append(payload);
}

constexpr size_t kHeader = 8;
constexpr uint32_t kMaxRecord = 16 << 20;  // 16 MB: anything bigger is garbage, not a record

// ---- Stage A: split a buffer into records, checking every bound -------------
// Returns nullopt if the buffer doesn't hold a whole number of valid-length records.
std::optional<std::vector<std::string>> ParseA(std::string_view buf) {
  std::vector<std::string> out;
  size_t pos = 0;
  while (pos < buf.size()) {
    if (buf.size() - pos < kHeader) {
      return std::nullopt;  // not even a header left
    }
    auto* p = reinterpret_cast<const unsigned char*>(buf.data() + pos);
    uint32_t len = LoadLE32(p);
    if (len > kMaxRecord || len > buf.size() - pos - kHeader) {
      return std::nullopt;  // no overflow: subtract, don't add
    }
    out.emplace_back(buf.substr(pos + kHeader, len));
    pos += kHeader + len;
  }
  return out;
}

// ---- Stages B and C: verify checksums; stop cleanly at a torn or corrupt record ----
enum class Status { Clean, TornTail, Corrupt };
struct ReplayResult {
  std::vector<std::string> records;
  size_t valid_bytes = 0;  // truncate the file here before appending again
  Status status = Status::Clean;
};

ReplayResult Replay(std::string_view buf) {
  ReplayResult r;
  size_t pos = 0;
  while (pos < buf.size()) {
    size_t left = buf.size() - pos;
    if (left < kHeader) {
      r.status = Status::TornTail;
      break;
    }  // crashed mid-header
    auto* p = reinterpret_cast<const unsigned char*>(buf.data() + pos);
    uint32_t len = LoadLE32(p), crc = LoadLE32(p + 4);
    if (len > kMaxRecord) {
      r.status = Status::Corrupt;
      break;
    }  // garbage length
    if (len > left - kHeader) {
      r.status = Status::TornTail;
      break;
    }  // crashed mid-payload
    std::string_view payload = buf.substr(pos + kHeader, len);
    if (Crc32(payload) != crc) {
      // A complete record with a bad checksum. If it's the very last record it is
      // most likely a torn write (pages written out of order); otherwise the log is
      // damaged in the middle, which must not be silently skipped.
      r.status = (pos + kHeader + len == buf.size()) ? Status::TornTail : Status::Corrupt;
      break;
    }
    r.records.emplace_back(payload);
    pos += kHeader + len;
    r.valid_bytes = pos;
  }
  return r;
}

// ---- Extension: read from a file in fixed chunks; records may span chunks ----
ReplayResult ReplayFile(const char* path, size_t chunk = 4096) {
  std::FILE* f = std::fopen(path, "rb");
  ReplayResult total;
  if (!f) {
    return total;
  }
  std::string carry;  // bytes of a record that started in an earlier chunk
  std::vector<char> buf(chunk);
  size_t consumed = 0;  // bytes before `carry` that were fully parsed
  for (;;) {
    size_t n = std::fread(buf.data(), 1, buf.size(), f);
    carry.append(buf.data(), n);
    ReplayResult part = Replay(carry);
    for (auto& rec : part.records) {
      total.records.push_back(std::move(rec));
    }
    consumed += part.valid_bytes;
    carry.erase(0, part.valid_bytes);  // keep only the unfinished record
    if (n == 0) {                      // end of file: whatever is left is the tail
      total.status = carry.empty() ? Status::Clean : part.status;
      break;
    }
    if (part.status == Status::Corrupt) {
      total.status = Status::Corrupt;
      break;
    }
  }
  total.valid_bytes = consumed;
  std::fclose(f);
  return total;
}

int main() {
  auto Parse = [](std::string_view s) { return *ParseA(s); };  // your Parse (no optional yet)
  // TEST 1: split the log into records
  std::string log;
  AppendRecord(log, "put AAPL 189.5");
  AppendRecord(log, "del MSFT");
  auto recs = Parse(log);
  assert(recs.size() == 2 && recs[0] == "put AAPL 189.5" && recs[1] == "del MSFT" &&
         "Parse() should return both records in order");
  // END TEST 1

  {
    auto Parse = ParseA;  // your Parse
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
  }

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
  return 0;
}

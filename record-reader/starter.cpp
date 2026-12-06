// Record reader. Write your code above main(); the tests are in main() below.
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

// ---- test helpers ----
// A log of four records: "put AAPL 189.5", "", 5000 x 'x', "del MSFT".
std::string FourRecordLog() {
  std::string log;
  AppendRecord(log, "put AAPL 189.5");
  AppendRecord(log, "");
  AppendRecord(log, std::string(5000, 'x'));
  AppendRecord(log, "del MSFT");
  return log;
}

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

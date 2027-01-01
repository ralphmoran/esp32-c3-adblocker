#include <unity.h>
#include <string>
#include "backup_rules.h"

struct Memory {
  std::string file[2];
  int open = -1, ended = 0;
  bool begin(int i) { open = i; return true; }
  bool write(const uint8_t* p, size_t n) { file[open].append((const char*)p, n); return true; }
  bool end() { ended++; return true; }
};
static std::string record(int i, const std::string& body) {
  uint8_t h[BACKUP_HEADER_LEN];
  backupHeader(h, i, body.size());
  return std::string((const char*)h, sizeof(h)) + body;
}
// Feeds `data` in pieces of `step` bytes.
static bool read(const std::string& data, size_t step, Memory& out) {
  BackupReader<2> reader;
  for (size_t at = 0; at < data.size(); at += step)
    if (!reader.feed((const uint8_t*)data.data() + at, std::min(step, data.size() - at), out)) return false;
  return reader.complete();
}
static const std::string GOOD = BACKUP_MARK + record(0, "ads.example\n") + record(1, "");

static void test_reads_in_any_pieces() {
  for (size_t step : {1, 3, 7, 1000}) {
    Memory out;
    TEST_ASSERT_TRUE(read(GOOD, step, out));
    TEST_ASSERT_EQUAL_STRING("ads.example\n", out.file[0].c_str());
    TEST_ASSERT_EQUAL(2, out.ended);
  }
}
static void test_refuses_damaged_files() {
  Memory a, b, c, d, e;
  TEST_ASSERT_FALSE(read("nonsense" + GOOD, 4, a));
  TEST_ASSERT_FALSE(read(GOOD.substr(0, GOOD.size() - 1), 4, b));        // cut short
  TEST_ASSERT_FALSE(read(GOOD + "x", 4, c));                             // extra bytes
  TEST_ASSERT_FALSE(read(BACKUP_MARK + record(1, "") + record(0, ""), 4, d));   // out of order
  std::string huge = BACKUP_MARK + record(0, "");
  huge[BACKUP_MARK_LEN + 4] = 1;                                         // claims 16 MB
  TEST_ASSERT_FALSE(read(huge, 4, e));
}
void setUp() {}
void tearDown() {}
int main() {
  UNITY_BEGIN();
  RUN_TEST(test_reads_in_any_pieces);
  RUN_TEST(test_refuses_damaged_files);
  return UNITY_END();
}

#include <string>
#include <unity.h>
#include "list_rules.h"

void setUp() {}
void tearDown() {}

struct Text {
  const char* p;
  int read() { return *p ? (unsigned char)*p++ : -1; }
};

static std::string entries(const char* file) {
  Text in{file};
  std::string out;
  forEachEntry(in, [&](const char* e) { out += e; out += '|'; return true; });
  return out;
}

static void test_reads_entries_with_either_line_ending() {
  TEST_ASSERT_EQUAL_STRING("a.com|b.org|c.net|", entries("a.com\r\nb.org\n\n\r\nc.net").c_str());
  TEST_ASSERT_EQUAL_STRING("", entries("").c_str());
}

static void test_an_overlong_line_is_cut_not_overrun() {
  const std::string file = std::string(500, 'a') + "\nok.com\n";
  TEST_ASSERT_EQUAL_STRING((std::string(DOMAIN_MAX, 'a') + "|ok.com|").c_str(), entries(file.c_str()).c_str());
}

static void test_stops_when_asked() {
  Text in{"a.com\nb.com\n"};
  int seen = 0;
  TEST_ASSERT_FALSE(forEachEntry(in, [&](const char*) { seen++; return false; }));
  TEST_ASSERT_EQUAL_INT(1, seen);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_reads_entries_with_either_line_ending);
  RUN_TEST(test_an_overlong_line_is_cut_not_overrun);
  RUN_TEST(test_stops_when_asked);
  return UNITY_END();
}

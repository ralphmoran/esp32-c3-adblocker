#include <unity.h>
#include <string.h>
#include "domain_rules.h"

void setUp() {}
void tearDown() {}

static void test_normalize_domain() {
  char out[DOMAIN_MAX + 1];
  TEST_ASSERT_TRUE(normalizeDomain("  WWW.Example.COM. ", out));
  TEST_ASSERT_EQUAL_STRING("example.com", out);
  TEST_ASSERT_FALSE(normalizeDomain("nodot", out));
  TEST_ASSERT_FALSE(normalizeDomain("bad domain.com", out));
  TEST_ASSERT_FALSE(normalizeDomain("<b>.com", out));
  TEST_ASSERT_FALSE(normalizeDomain("a.com\nb.com", out));
  TEST_ASSERT_FALSE(normalizeDomain("", out));
  char longName[200]; memset(longName, 'a', 199); longName[199] = 0; longName[5] = '.';
  TEST_ASSERT_FALSE(normalizeDomain(longName, out));
}

static void test_clean_device_name() {
  char out[NAME_MAX_LEN + 1];
  cleanName("  Living\troom\n TV  ", out);
  TEST_ASSERT_EQUAL_STRING("Livingroom TV", out);
  cleanName("abcdefghijklmnopqrstuvwxyz0123456789", out);
  TEST_ASSERT_EQUAL_UINT32(NAME_MAX_LEN, strlen(out));
  cleanName("\x01\x02", out);
  TEST_ASSERT_EQUAL_STRING("", out);
}

static void test_recent_counts_repeats_and_evicts_oldest() {
  RecentBlocked r;
  r.add("a.com", 1, 100);
  r.add("a.com", 2, 200);
  TEST_ASSERT_EQUAL_INT(1, r.size());
  TEST_ASSERT_EQUAL_UINT32(2, r.at(0).count);
  TEST_ASSERT_EQUAL_UINT32(2, r.at(0).ip);
  char name[16];
  for (int i = 1; i < RecentBlocked::CAPACITY; i++) { snprintf(name, sizeof(name), "d%d.com", i); r.add(name, 1, 200 + i); }
  r.add("new.com", 1, 1000);                       // full: a.com (t=200) is the oldest
  TEST_ASSERT_EQUAL_INT(RecentBlocked::CAPACITY, r.size());
  for (int i = 0; i < r.size(); i++) TEST_ASSERT_TRUE(strcmp(r.at(i).domain, "a.com") != 0);
}

static void test_recent_ignores_unsafe_names() {
  RecentBlocked r;
  r.add("evil\"}.com", 1, 1);
  TEST_ASSERT_EQUAL_INT(0, r.size());
}

static void test_parse_mac() {
  uint8_t m[6];
  TEST_ASSERT_TRUE(parseMac("02:00:00:AA:BB:fc", m));
  TEST_ASSERT_EQUAL_HEX8(0x02, m[0]);
  TEST_ASSERT_EQUAL_HEX8(0xFC, m[5]);
  TEST_ASSERT_FALSE(parseMac("00:00:00:00:00:00", m));   // unknown MAC
  TEST_ASSERT_FALSE(parseMac("02:00:00:aa:bb", m));
  TEST_ASSERT_FALSE(parseMac("02:00:00:aa:bb:fc0", m));
  TEST_ASSERT_FALSE(parseMac("02-00-00-aa-bb-fc", m));
  TEST_ASSERT_FALSE(parseMac("zz:00:00:aa:bb:fc", m));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_parse_mac);
  RUN_TEST(test_normalize_domain);
  RUN_TEST(test_clean_device_name);
  RUN_TEST(test_recent_counts_repeats_and_evicts_oldest);
  RUN_TEST(test_recent_ignores_unsafe_names);
  return UNITY_END();
}

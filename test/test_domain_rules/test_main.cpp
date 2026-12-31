#include <unity.h>
#include <string.h>
#include "domain_rules.h"

void setUp() {}
void tearDown() {}

static void test_normalize_domain() {
  char out[DOMAIN_MAX + 1];
  TEST_ASSERT_TRUE(normalizeDomain("  WWW.Example.COM. ", out));
  TEST_ASSERT_EQUAL_STRING("example.com", out);
  TEST_ASSERT_TRUE(normalizeDomain("*.example.com", out));
  TEST_ASSERT_EQUAL_STRING("example.com", out);
  TEST_ASSERT_FALSE(normalizeDomain("ads*.example.com", out));
  TEST_ASSERT_FALSE(normalizeDomain("*.com", out));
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

static void test_log_keeps_one_row_per_device_and_domain() {
  QueryLog<4> log;
  log.add("a.com", 1, Outcome::ListBlocked, 100);
  log.add("www.A.com", 1, Outcome::ListBlocked, 200);          // same entry after normalising
  log.add("a.com", 2, Outcome::ListBlocked, 300);              // other device
  log.add("a.com", 1, Outcome::Allowed, 400);             // same device, allowed this time
  TEST_ASSERT_EQUAL_INT(2, log.size());
  TEST_ASSERT_EQUAL_UINT32(3, log.at(0).count);
  TEST_ASSERT_EQUAL_UINT32(400, log.at(0).when);
  TEST_ASSERT_TRUE(log.at(0).outcome == Outcome::Allowed);
}

static void test_log_never_grows_and_evicts_the_oldest() {
  QueryLog<4> log;
  char name[16];
  for (int i = 0; i < 1000; i++) { snprintf(name, sizeof(name), "d%d.com", i); log.add(name, 1, Outcome::Allowed, i); }
  TEST_ASSERT_EQUAL_INT(4, log.size());
  for (int i = 0; i < log.size(); i++) TEST_ASSERT_TRUE(log.at(i).when >= 996);
}

static void test_busy_device_cannot_push_out_a_quiet_one() {
  QueryLog<4> log;
  log.add("quiet.com", 7, Outcome::Allowed, 1);
  char name[16];
  for (int i = 0; i < 100; i++) { snprintf(name, sizeof(name), "d%d.com", i); log.add(name, 1, Outcome::Allowed, 10 + i); }
  bool kept = false; int busy = 0;
  for (int i = 0; i < log.size(); i++) { if (log.at(i).ip == 7) kept = true; else { busy++; TEST_ASSERT_TRUE(log.at(i).when >= 107); } }
  TEST_ASSERT_TRUE(kept);
  TEST_ASSERT_EQUAL_INT(3, busy);              // its own newest three
}

static void test_log_ignores_unsafe_names() {
  QueryLog<4> log;
  log.add("evil\"}.com", 1, Outcome::ListBlocked, 1);
  TEST_ASSERT_EQUAL_INT(0, log.size());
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

static void test_log_entries_follow_a_device_to_its_new_address() {
  QueryLog<4> log;
  log.add("a.com", 1, Outcome::Allowed, 10);
  log.add("b.com", 2, Outcome::Allowed, 20);
  log.move(1, 3);
  TEST_ASSERT_EQUAL_UINT32(3, log.at(0).ip);
  TEST_ASSERT_EQUAL_UINT32(2, log.at(1).ip);
}

static void test_a_filtered_name_stays_marked_until_the_filter_stops() {
  QueryLog<4> log;
  log.add("x.com", 1, Outcome::FamilyChecked, 1);
  log.filtered("x.com", 1);
  log.add("x.com", 1, Outcome::FamilyChecked, 2);      // the phone's next record type
  TEST_ASSERT_TRUE(log.at(0).outcome == Outcome::FamilyBlocked);
  TEST_ASSERT_TRUE(isRefused(log.at(0).outcome));
  log.add("x.com", 1, Outcome::Allowed, 3);            // filter switched off
  TEST_ASSERT_FALSE(isRefused(log.at(0).outcome));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_a_filtered_name_stays_marked_until_the_filter_stops);
  RUN_TEST(test_log_entries_follow_a_device_to_its_new_address);
  RUN_TEST(test_parse_mac);
  RUN_TEST(test_normalize_domain);
  RUN_TEST(test_clean_device_name);
  RUN_TEST(test_log_keeps_one_row_per_device_and_domain);
  RUN_TEST(test_log_never_grows_and_evicts_the_oldest);
  RUN_TEST(test_log_ignores_unsafe_names);
  RUN_TEST(test_busy_device_cannot_push_out_a_quiet_one);
  return UNITY_END();
}

#include <unity.h>
#include <string.h>
#include "auth_rules.h"

void setUp() {}
void tearDown() {}

static void test_new_password_rules() {
  char long64[65]; memset(long64, 'a', 64); long64[64] = 0;
  TEST_ASSERT_TRUE(checkNewPassword("abcdefg", "abcdefg") == PassError::TooShort);
  TEST_ASSERT_TRUE(checkNewPassword(long64, long64) == PassError::TooLong);
  TEST_ASSERT_TRUE(checkNewPassword("abcdefgh", "abcdefgi") == PassError::Mismatch);
  TEST_ASSERT_TRUE(checkNewPassword("abcdefgh", "abcdefgh") == PassError::None);
}

static void test_same_password() {
  TEST_ASSERT_TRUE(samePassword("secret123", "secret123"));
  TEST_ASSERT_FALSE(samePassword("secret123", "secret12"));
  TEST_ASSERT_FALSE(samePassword("secret123", "secret1234"));
  TEST_ASSERT_FALSE(samePassword("", "a"));
}

static void test_locks_after_five_failures_per_client() {
  LockoutTable t;
  for (int i = 0; i < 4; i++) t.recordFailure(1, 1000);
  TEST_ASSERT_FALSE(t.isLocked(1, 1000));
  t.recordFailure(1, 1000);
  TEST_ASSERT_TRUE(t.isLocked(1, 1000));
  TEST_ASSERT_FALSE(t.isLocked(2, 1000));
  TEST_ASSERT_FALSE(t.isLocked(1, 31000));
}

static void test_lock_survives_millis_wrap() {
  LockoutTable t;
  uint32_t now = 0xFFFFFF00u;
  for (int i = 0; i < 5; i++) t.recordFailure(1, now);
  TEST_ASSERT_TRUE(t.isLocked(1, now + 1000));      // wrapped past zero
  TEST_ASSERT_FALSE(t.isLocked(1, now + 30000));
}

static void test_success_clears_failures() {
  LockoutTable t;
  for (int i = 0; i < 4; i++) t.recordFailure(1, 0);
  t.recordSuccess(1);
  t.recordFailure(1, 0);
  TEST_ASSERT_FALSE(t.isLocked(1, 0));
}

static void test_locked_client_is_not_evicted_by_others() {
  LockoutTable t;
  for (int i = 0; i < 5; i++) t.recordFailure(1, 0);
  for (uint32_t ip = 2; ip < 40; ip++) t.recordFailure(ip, 10);
  TEST_ASSERT_TRUE(t.isLocked(1, 20));
}

static void test_setup_code_uses_unambiguous_alphabet() {
  uint8_t rnd[SETUP_CODE_LEN] = {0, 31, 32, 63, 64, 100, 200, 255, 1, 2, 3, 4};
  char code[SETUP_CODE_LEN + 1];
  makeSetupCode(rnd, code);
  TEST_ASSERT_EQUAL_UINT32(SETUP_CODE_LEN, strlen(code));
  TEST_ASSERT_EQUAL_CHAR('A', code[0]);
  TEST_ASSERT_EQUAL_CHAR('9', code[1]);
  TEST_ASSERT_NULL(strpbrk(code, "IO01"));
}

static void test_only_basic_auth_headers_are_accepted() {
  TEST_ASSERT_TRUE(isBasicAuth("Basic YWRtaW46eA=="));
  TEST_ASSERT_FALSE(isBasicAuth("admin"));            // ESP32 core accepts this without a password
  TEST_ASSERT_FALSE(isBasicAuth("Digest username=\"admin\""));
  TEST_ASSERT_FALSE(isBasicAuth("Basicadmin"));
  TEST_ASSERT_FALSE(isBasicAuth(""));
}

static void test_many_addresses_slow_strangers_but_shut_nobody_out() {
  LockoutTable t;
  t.recordSuccess(100);
  t.recordSuccess(101);
  for (uint32_t i = 0; i < 20; i++) t.recordFailure(1 + i % 9, 1000 + i);
  TEST_ASSERT_TRUE(t.takeTurn(100, 2000));
  TEST_ASSERT_TRUE(t.takeTurn(101, 2000));
  for (int i = 0; i < 50; i++) TEST_ASSERT_FALSE(t.isLocked(50, 2000));   // looking costs no turn
  TEST_ASSERT_TRUE(t.takeTurn(50, 2000));
  TEST_ASSERT_FALSE(t.takeTurn(51, 2500));
  TEST_ASSERT_TRUE(t.takeTurn(51, 4100));
  TEST_ASSERT_TRUE(t.takeTurn(52, 40000));
  TEST_ASSERT_TRUE(t.takeTurn(53, 40001));
}

static void test_slow_mistakes_do_not_lock_everyone() {
  LockoutTable t;
  for (uint32_t i = 0; i < 40; i++) t.recordFailure(1000 + i, i * 70000);
  TEST_ASSERT_FALSE(t.isLocked(50, 40 * 70000));
}

static void test_an_ended_lock_stays_ended_when_the_clock_wraps() {
  LockoutTable t;
  for (int i = 0; i < 5; i++) t.recordFailure(7, 1000);
  TEST_ASSERT_TRUE(t.isLocked(7, 2000));
  TEST_ASSERT_FALSE(t.isLocked(7, 40000));
  TEST_ASSERT_FALSE(t.isLocked(7, 0x90000000u));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_many_addresses_slow_strangers_but_shut_nobody_out);
  RUN_TEST(test_slow_mistakes_do_not_lock_everyone);
  RUN_TEST(test_an_ended_lock_stays_ended_when_the_clock_wraps);
  RUN_TEST(test_only_basic_auth_headers_are_accepted);
  RUN_TEST(test_new_password_rules);
  RUN_TEST(test_same_password);
  RUN_TEST(test_locks_after_five_failures_per_client);
  RUN_TEST(test_lock_survives_millis_wrap);
  RUN_TEST(test_success_clears_failures);
  RUN_TEST(test_locked_client_is_not_evicted_by_others);
  RUN_TEST(test_setup_code_uses_unambiguous_alphabet);
  return UNITY_END();
}

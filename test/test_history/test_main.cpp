#include <unity.h>
#include "history.h"

void setUp() {}
void tearDown() {}

static void test_oldest_samples_are_dropped_and_values_fit() {
  History<3> h;
  TEST_ASSERT_EQUAL_INT(0, h.size());
  h.add(41.26f, 1, 2);
  TEST_ASSERT_EQUAL_INT(412, h.at(0).temp10);
  for (int i = 2; i <= 4; i++) h.add(0, i, 100000);
  TEST_ASSERT_EQUAL_INT(3, h.size());
  TEST_ASSERT_EQUAL_INT(2, h.at(0).blocked);
  TEST_ASSERT_EQUAL_INT(4, h.at(2).blocked);
  TEST_ASSERT_EQUAL_INT(65535, h.at(0).allowed);
}

static void test_device_activity_shifts_and_saturates() {
  Buckets<3> b = {};
  b.count(); b.count(); b.shift(); b.count();
  TEST_ASSERT_EQUAL_INT(0, b.n[0]);
  TEST_ASSERT_EQUAL_INT(2, b.n[1]);
  TEST_ASSERT_EQUAL_INT(1, b.n[2]);
  for (int i = 0; i < 70000; i++) b.count();
  TEST_ASSERT_EQUAL_INT(65535, b.n[2]);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_device_activity_shifts_and_saturates);
  RUN_TEST(test_oldest_samples_are_dropped_and_values_fit);
  return UNITY_END();
}

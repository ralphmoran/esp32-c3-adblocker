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

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_oldest_samples_are_dropped_and_values_fit);
  return UNITY_END();
}

#include <unity.h>
#include <string.h>
#include "dns_rules.h"

void setUp() {}
void tearDown() {}

// id, flags, counts, then the question "a.com A IN"
static const uint8_t REPLY[] = {0x12,0x34, 0x81,0x80, 0,1, 0,0, 0,0, 0,0, 1,'a',3,'c','o','m',0, 0,1, 0,1};
static const int QL = sizeof(REPLY) - 12;

static void test_reply_returns_to_its_client() {
  PendingTable<4> t;
  t.add(0x1234, 0xBEEF, 10, 5353, REPLY + 12, QL, 1000);
  PendingQuery q;
  TEST_ASSERT_TRUE(t.take(REPLY, sizeof(REPLY), 1100, q));
  TEST_ASSERT_EQUAL_HEX16(0xBEEF, q.clientId);
  TEST_ASSERT_EQUAL_UINT32(10, q.ip);
  TEST_ASSERT_EQUAL_UINT16(5353, q.port);
  TEST_ASSERT_FALSE(t.take(REPLY, sizeof(REPLY), 1100, q));   // answered once only
}

static void test_wrong_id_question_or_late_reply_is_refused() {
  PendingTable<4> t; PendingQuery q;
  t.add(0x9999, 1, 10, 1, REPLY + 12, QL, 0);
  TEST_ASSERT_FALSE(t.take(REPLY, sizeof(REPLY), 1, q));
  uint8_t other[QL]; memcpy(other, REPLY + 12, QL); other[1] = 'b';
  t.add(0x1234, 1, 10, 1, other, QL, 0);
  TEST_ASSERT_FALSE(t.take(REPLY, sizeof(REPLY), 1, q));
  TEST_ASSERT_FALSE(t.take(REPLY, 14, 1, q));                 // shorter than the question
  t.add(0x1234, 1, 10, 1, REPLY + 12, QL, 0);
  TEST_ASSERT_FALSE(t.take(REPLY, sizeof(REPLY), PENDING_TIMEOUT_MS + 1, q));
}

static void test_full_table_drops_the_oldest() {
  PendingTable<2> t; PendingQuery q;
  t.add(0x1234, 1, 1, 1, REPLY + 12, QL, 100);
  t.add(0x0002, 2, 2, 2, REPLY + 12, QL, 200);
  t.add(0x0003, 3, 3, 3, REPLY + 12, QL, 300);
  TEST_ASSERT_FALSE(t.take(REPLY, sizeof(REPLY), 301, q));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_reply_returns_to_its_client);
  RUN_TEST(test_wrong_id_question_or_late_reply_is_refused);
  RUN_TEST(test_full_table_drops_the_oldest);
  return UNITY_END();
}

#include <unity.h>
#include <string.h>
#include "dns_rules.h"

void setUp() {}
void tearDown() {}

// id, flags, counts, then the question "a.com A IN"
static const uint8_t REPLY[] = {0x12,0x34, 0x81,0x80, 0,1, 0,0, 0,0, 0,0, 1,'a',3,'c','o','m',0, 0,1, 0,1};
static const int QL = sizeof(REPLY) - 12;
static const uint32_t DNS = 9;   // the resolver asked

static void test_reply_returns_to_its_client() {
  PendingTable<4> t;
  t.add(0x1234, 0xBEEF, 10, 5353, REPLY + 12, QL, 1000, DNS);
  PendingQuery q;
  TEST_ASSERT_TRUE(t.take(REPLY, sizeof(REPLY), 1100, DNS, q));
  TEST_ASSERT_EQUAL_HEX16(0xBEEF, q.clientId);
  TEST_ASSERT_EQUAL_UINT32(10, q.ip);
  TEST_ASSERT_EQUAL_UINT16(5353, q.port);
  TEST_ASSERT_FALSE(t.take(REPLY, sizeof(REPLY), 1100, DNS, q));   // answered once only
}

static void test_wrong_id_question_or_late_reply_is_refused() {
  PendingTable<4> t; PendingQuery q;
  t.add(0x9999, 1, 10, 1, REPLY + 12, QL, 0, DNS);
  TEST_ASSERT_FALSE(t.take(REPLY, sizeof(REPLY), 1, DNS, q));
  uint8_t other[QL]; memcpy(other, REPLY + 12, QL); other[1] = 'b';
  t.add(0x1234, 1, 10, 1, other, QL, 0, DNS);
  TEST_ASSERT_FALSE(t.take(REPLY, sizeof(REPLY), 1, DNS, q));
  TEST_ASSERT_FALSE(t.take(REPLY, 14, 1, DNS, q));                 // shorter than the question
  t.add(0x1234, 1, 10, 1, REPLY + 12, QL, 0, DNS);
  TEST_ASSERT_FALSE(t.take(REPLY, sizeof(REPLY), PENDING_TIMEOUT_MS + 1, DNS, q));
}

static void test_only_the_resolver_asked_may_answer() {
  PendingTable<4> t; PendingQuery q;
  t.add(0x1234, 1, 10, 1, REPLY + 12, QL, 0, DNS);
  TEST_ASSERT_FALSE(t.take(REPLY, sizeof(REPLY), 1, DNS + 1, q));
  TEST_ASSERT_TRUE(t.take(REPLY, sizeof(REPLY), 1, DNS, q));
}

static void test_a_null_address_means_the_resolver_refused() {
  uint8_t r[sizeof(REPLY) + 16];
  memcpy(r, REPLY, sizeof(REPLY));
  r[7] = 1;                                              // one answer
  const uint8_t a[] = {0xC0, 12, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4, 0, 0, 0, 0};
  memcpy(r + sizeof(REPLY), a, sizeof(a));
  TEST_ASSERT_TRUE(isNullAnswer(r, sizeof(r), QL));
  TEST_ASSERT_FALSE(isNullAnswer(r, sizeof(r) - 1, QL));  // cut short
  r[sizeof(r) - 1] = 7;
  TEST_ASSERT_FALSE(isNullAnswer(r, sizeof(r), QL));
  TEST_ASSERT_FALSE(isNullAnswer(REPLY, sizeof(REPLY), QL));
}

static void test_full_table_drops_the_oldest() {
  PendingTable<2> t; PendingQuery q;
  t.add(0x1234, 1, 1, 1, REPLY + 12, QL, 100, DNS);
  t.add(0x0002, 2, 2, 2, REPLY + 12, QL, 200, DNS);
  t.add(0x0003, 3, 3, 3, REPLY + 12, QL, 300, DNS);
  TEST_ASSERT_FALSE(t.take(REPLY, sizeof(REPLY), 301, DNS, q));
}

static void test_only_plain_queries_are_accepted() {
  uint8_t q[12] = {0,1, 0x01,0x00, 0,1, 0,0, 0,0, 0,0};
  TEST_ASSERT_TRUE(isPlainQuery(q, 12));
  TEST_ASSERT_FALSE(isPlainQuery(q, 11));
  q[2] = 0x81; TEST_ASSERT_FALSE(isPlainQuery(q, 12));          // a response
  q[2] = 0x29; TEST_ASSERT_FALSE(isPlainQuery(q, 12));          // opcode 5, update
  q[2] = 0x01; q[5] = 2; TEST_ASSERT_FALSE(isPlainQuery(q, 12));  // two questions
}

static void test_oversized_reply_is_cut_to_the_question() {
  uint8_t r[sizeof(REPLY)]; memcpy(r, REPLY, sizeof(r)); r[7] = 9; r[11] = 1;
  TEST_ASSERT_EQUAL_INT((int)sizeof(REPLY), truncateReply(r, QL));
  TEST_ASSERT_EQUAL_HEX8(0x83, r[2]);                           // truncated flag set
  TEST_ASSERT_EQUAL_UINT8(1, r[5]);
  TEST_ASSERT_EQUAL_UINT8(0, r[7]); TEST_ASSERT_EQUAL_UINT8(0, r[11]);
}

static const uint8_t PHONE[6] = {2,0,0,0,0,1}, LAPTOP[6] = {2,0,0,0,0,2}, NONE[6] = {0};

static void test_ban_follows_the_device_not_the_address() {
  BanList<4> l;
  TEST_ASSERT_TRUE(l.toggle(PHONE, 10));
  TEST_ASSERT_TRUE(l.has(PHONE, 99));         // new address, still banned
  TEST_ASSERT_FALSE(l.has(LAPTOP, 10));       // another device inherits the address
  TEST_ASSERT_TRUE(l.has(NONE, 10));          // MAC not learned yet: address decides
  TEST_ASSERT_TRUE(l.toggle(PHONE, 99));      // unban from the new address
  TEST_ASSERT_EQUAL_INT(0, l.size());
}

static void test_ban_without_mac_and_full_list() {
  BanList<2> l;
  TEST_ASSERT_TRUE(l.toggle(NONE, 1)); TEST_ASSERT_TRUE(l.toggle(PHONE, 2));
  TEST_ASSERT_TRUE(l.has(LAPTOP, 1));         // an old address-only ban still applies
  TEST_ASSERT_FALSE(l.toggle(LAPTOP, 3));
  TEST_ASSERT_TRUE(l.toggle(PHONE, 2));       // unban works when full
  TEST_ASSERT_EQUAL_INT(1, l.size());
}

void test_one_slow_reply_does_not_move_the_reply_time(void) {
  ReplyTimes times = {};
  TEST_ASSERT_EQUAL_UINT32(0, times.median());
  for (int i = 0; i < 20; i++) times.add(16);
  times.add(1000);
  TEST_ASSERT_EQUAL_UINT32(16, times.median());
  for (int i = 0; i < ReplyTimes::N; i++) times.add(200);      // a real slowdown does show
  TEST_ASSERT_EQUAL_UINT32(200, times.median());
}

static void test_bonus_time_ends() {
  BonusList<1> bonus;
  const uint8_t a[6] = {2, 0, 0, 0, 0, 1}, b[6] = {2, 0, 0, 0, 0, 2}, none[6] = {};
  TEST_ASSERT_FALSE(bonus.grant(none, 100, 60));
  TEST_ASSERT_TRUE(bonus.grant(a, 100, 60));
  TEST_ASSERT_EQUAL(30, bonus.left(a, 130));
  TEST_ASSERT_FALSE(bonus.grant(b, 130, 60));       // the one place is taken
  TEST_ASSERT_TRUE(bonus.grant(a, 130, 0));
  TEST_ASSERT_EQUAL(0, bonus.left(a, 130));
  TEST_ASSERT_TRUE(bonus.grant(b, 130, 60));
}
static void test_known_devices_forget_the_oldest() {
  MacSet<2> known;
  const uint8_t a[6] = {2, 0, 0, 0, 0, 1}, b[6] = {2, 0, 0, 0, 0, 2}, c[6] = {2, 0, 0, 0, 0, 3};
  known.add(a); known.add(a); known.add(b);
  TEST_ASSERT_EQUAL(2, known.n);
  known.add(c);
  TEST_ASSERT_FALSE(known.has(a));
  TEST_ASSERT_TRUE(known.has(b) && known.has(c));
}
int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_reply_returns_to_its_client);
  RUN_TEST(test_wrong_id_question_or_late_reply_is_refused);
  RUN_TEST(test_only_the_resolver_asked_may_answer);
  RUN_TEST(test_a_null_address_means_the_resolver_refused);
  RUN_TEST(test_full_table_drops_the_oldest);
  RUN_TEST(test_only_plain_queries_are_accepted);
  RUN_TEST(test_oversized_reply_is_cut_to_the_question);
  RUN_TEST(test_ban_follows_the_device_not_the_address);
  RUN_TEST(test_ban_without_mac_and_full_list);
  RUN_TEST(test_one_slow_reply_does_not_move_the_reply_time);
  RUN_TEST(test_bonus_time_ends);
  RUN_TEST(test_known_devices_forget_the_oldest);
  return UNITY_END();
}
